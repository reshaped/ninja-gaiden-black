// voice playback controls and APU register updates

#include <dsound.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/apu.h"
#include "dsound/arithmetic.h"
#include "dsound/buffer.h"
#include "dsound/core.h"
#include "dsound/directsound.h"
#include "dsound/ds3d.h"
#include "dsound/guard.h"
#include "dsound/hrtf.h"
#include "dsound/list.h"
#include "dsound/ref_count.h"
#include "dsound/settings.h"
#include "dsound/voice.h"

// the format word's other bits
#define MCPX_FORMAT_MIXBINS 0x3ff // the last two mix bins, five bits each
#define MCPX_FORMAT_HEADROOM 0xe000
// bits 16 to 20 hold the channel count minus one or, for MCPX_FORMAT_MULTIPASS,
// the input mix bin
#define MCPX_FORMAT_SAMPLES_PER_BLOCK 0x1f0000
#define MCPX_FORMAT_MULTIPASS 0x200000
#define MCPX_FORMAT_STREAM 0x1000000
#define MCPX_FORMAT_CLEAR_MIX 0x4000000 // clear the mix bin once played
#define MCPX_FORMAT_STEREO 0x8000000 // more than one channel
// sample size and container size
#define MCPX_FORMAT_SAMPLE 0xf0000000
#define MCPX_FORMAT_PCM8 0x00000000
#define MCPX_FORMAT_PCM16 0x50000000
#define MCPX_FORMAT_PCM24 0xe0000000
#define MCPX_FORMAT_PCM32 0xf0000000
#define MCPX_FORMAT_ADPCM 0xa0000000
// a DSBCAPS_MIXIN voice's, which plays MIXBIN_SUBMIX
#define MCPX_FORMAT_MIXIN                                                      \
    (MCPX_FORMAT_CLEAR_MIX | MCPX_FORMAT_MULTIPASS | MIXBIN_SUBMIX << 16)

// two bits for filter mode and three for Q in the misc word
#define MCPX_MISC_FILTER 0x1f0000
#define MCPX_MISC_MODE_SHIFT 16
#define MCPX_MISC_Q_SHIFT 18
#define MCPX_MISC_STREAM 0x800000

// set this bit in PIO_VOICE_PAUSE to pause, clear it to resume
#define MCPX_PAUSE_ON 0x40000
// in PIO_SET_ANTECEDENT_VOICE's word, a list's number plus 1, for its head
#define MCPX_ANTECEDENT_LIST 0x30000
#define MCPX_NO_HRIR 0xffff // PIO_SET_VOICE_TAR_HRTF's word for no slot
// number of PIO_SET_HRIR words before PIO_SET_HRIR_X. each holds two taps from
// each HRIR
#define HRIR_WORDS (HRIR_BYTES / 2 - 1)
// the delay's place in PIO_SET_HRIR_X's word
#define HRIR_DELAY_SHIFT 25
#define MCPX_HW_VOICE_POSITION 0xffffff // sample position mask for dwPosition
#define START_FIFO_ROOM 0x80 // in bytes
// how long a voice may take to stop: half a second, in units of 100 ns
#define STOP_TIMEOUT 5000000
#define RESULT_VOLUMES                                                         \
    (RESULT_DISTANCE_VOLUME | RESULT_CONE_VOLUME | RESULT_FRONT_BACK_VOLUME |  \
     RESULT_CENTER_VOLUME | RESULT_I3DL2_LEVELS)

// the offsets of the registers of one of the voice processor's lists. each
// register holds the number of a hardware voice
struct VoiceListRegisters {
    DWORD dwTop; // first hardware voice on the list
    DWORD dwCurrent; // current hardware voice
    DWORD dwNext; // next hardware voice
};

VoiceListRegisters voice_list_registers[MCPX_LISTS] = {
#include "dsound/voice/voice_list_registers.inc"
};

// both HRIRs of a voice without angles, or of a source in DS3DMODE_DISABLE
BYTE default_hrir[HRIR_BYTES] = {
#include "dsound/voice/default_hrir.inc"
};

DWORD voice_forced_stop_count;

// @asm operand: modify the word directly in memory. the compiler loads a
// volatile word into a register before changing it
void __fastcall dsound_word_and(volatile WORD *pwFlags, WORD wMask)
{
#ifdef NGB_ARM64
    *pwFlags = *pwFlags & wMask;
#else
    // clang-format off
    __asm {
        and word ptr [ecx], dx
    }
    // clang-format on
#endif
}

void dsound_hrtf_call_hrir_pair(float flAzimuth, float flElevation, BOOL fFold,
                                const BYTE **ppbHrirs)
{
    hrtf_functions.pfnHrirPair(flAzimuth, flElevation, fFold, ppbHrirs);
}

void CMcpxNotifier::Reset()
{
    for (DWORD i = 0; i < m_dwCount; i++) {
        m_paNotifications[i].bStatus = NOTIFICATION_RESET;
    }
}

HRESULT CMcpxVoice::InitializeVoice(BOOL fStream)
{
    HRESULT hr = DS_OK;
    if (fStream) {
        m_dwFormat |= MCPX_FORMAT_STREAM;
    }
    if (m_pSettings->m_dwFlags & DSBCAPS_MIXIN) {
        m_dwFormat |= MCPX_FORMAT_MIXIN;
    }
    if (fStream) {
        m_dwMisc |= MCPX_MISC_STREAM;
    }
    if (!(m_pSettings->m_dwFlags & VOICE_MIXES)) {
        m_dwFormat |= MCPX_FORMAT_HEADROOM;
    }
    if (m_pSettings->m_dwFlags & DSBCAPS_MIXIN) {
        m_bVoiceCount = 1;
    } else {
        hr = CommitFormat();
    }
    return hr;
}

HRESULT CMcpxVoice::CommitFormat()
{
    AutoIrql irql;
    HRESULT hr = DS_OK;
    // allocate one hardware voice per pair of channels and one for a final
    // unpaired channel
    BYTE bVoiceCount = ((m_pSettings->m_Format.bChannelCount - 1) >> 1) + 1;
    if (bVoiceCount != m_bVoiceCount) {
        if (m_wFlags & MCPX_VOICE_ALLOCATED) {
            hr = DSERR_INVALIDCALL;
        } else {
            m_bVoiceCount = bVoiceCount;
        }
    }
    if (SUCCEEDED(hr)) {
        switch (m_pSettings->m_Format.wFormatTag) {
        case WAVE_FORMAT_PCM:
            switch (m_pSettings->m_Format.bBitsPerSample) {
            case 8:
                m_dwFormat =
                    (m_dwFormat & ~MCPX_FORMAT_SAMPLE) | MCPX_FORMAT_PCM8;
                break;
            case 16:
                m_dwFormat =
                    (m_dwFormat & ~MCPX_FORMAT_SAMPLE) | MCPX_FORMAT_PCM16;
                break;
            case 24:
                m_dwFormat =
                    (m_dwFormat & ~MCPX_FORMAT_SAMPLE) | MCPX_FORMAT_PCM24;
                break;
            case 32:
                m_dwFormat =
                    (m_dwFormat & ~MCPX_FORMAT_SAMPLE) | MCPX_FORMAT_PCM32;
                break;
            }
            break;
        case WAVE_FORMAT_XBOX_ADPCM:
            m_dwFormat = (m_dwFormat & ~MCPX_FORMAT_SAMPLE) | MCPX_FORMAT_ADPCM;
            break;
        }
        m_dwFormat = (m_dwFormat & ~MCPX_FORMAT_SAMPLES_PER_BLOCK) |
                     ((m_pSettings->m_Format.bChannelCount - 1) << 16 &
                      MCPX_FORMAT_SAMPLES_PER_BLOCK);
        if (m_pSettings->m_Format.bChannelCount == 1) {
            m_dwFormat &= ~MCPX_FORMAT_STEREO;
        } else {
            m_dwFormat |= MCPX_FORMAT_STEREO;
        }
        if (m_wFlags & MCPX_VOICE_ALLOCATED) {
            MCPX_VP_WAIT(m_bVoiceCount * 2);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
                MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
            }
        }
    }
    return hr;
}

void CMcpxVoice::FreeHardwareVoices()
{
    AutoIrql irql;
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            memset((void *)&MCPX_VOICES[m_awVoices[i]], 0,
                   sizeof(McpxHardwareVoice));
            MCPX_VOICES[m_awVoices[i]].dwPitchLink = m_awVoices[i];
        }
        m_Notifier.Clear();
        m_pApu->FreeVoices(this);
        dsound_word_and(&m_wFlags, MCPX_VOICE_PERSIST);
    }
}

void CMcpxVoice::GetMixBins(DWORD *pdwMixBins, DWORD *pdwFormat)
{
    DWORD adwMixBins[DSMIXBIN_ASSIGNMENT_MAX];
    DWORD dwCount;
    for (dwCount = 0; dwCount < m_pSettings->m_dwMixBinCount; dwCount++) {
        adwMixBins[dwCount] = m_pSettings->m_abMixBins[dwCount];
    }
    DWORD i;
    for (DWORD dwMixBin = 0; dwCount < DSMIXBIN_ASSIGNMENT_MAX; dwMixBin++) {
        for (i = 0; i < dwCount; i++) {
            if (dwMixBin == adwMixBins[i]) {
                break;
            }
        }
        if (i >= dwCount) {
            adwMixBins[dwCount++] = dwMixBin;
        }
    }
    // pack five bits per mix bin. three bins start at bit 0 and three at bit
    // 16. the final two start at bit 0 of the format word
    *pdwMixBins = 0;
    for (i = 0; i < 3; i++) {
        *pdwMixBins |= adwMixBins[i] << (i * 5);
    }
    for (; i < 6; i++) {
        *pdwMixBins |= adwMixBins[i] << (i * 5 + 1);
    }
    *pdwFormat &= ~MCPX_FORMAT_MIXBINS;
    for (; i < DSMIXBIN_ASSIGNMENT_MAX; i++) {
        *pdwFormat |= adwMixBins[i] << ((i - 6) * 5);
    }
}

void CMcpxVoice::GetVolumes(VoiceVolumes *pVolumes)
{
    BOOL f3d = FALSE;
    LONG lSourceVolume;
    LONG lCrosstalkFront;
    LONG lCrosstalkBack;
    LONG lCenter;
    LONG lReverb;
    if (m_pSettings->m_p3dResults &&
        (m_pSettings->m_dwFlags & VOICE_APPLY_RESULTS)) {
        lSourceVolume = m_pSettings->m_p3dResults->lConeVolume +
                        m_pSettings->m_p3dResults->lDistanceVolume;
        if (lSourceVolume < DSBVOLUME_MIN) {
            lSourceVolume = DSBVOLUME_MIN;
        } else if (lSourceVolume > 0) {
            lSourceVolume = 0;
        }
        lCrosstalkFront = m_pSettings->m_p3dResults->lDirectLevel +
                          m_pSettings->m_p3dResults->lFrontPairVolume +
                          m_pSettings->m_p3dResults->lFrontVolume +
                          lSourceVolume;
        if (lCrosstalkFront < DSBVOLUME_MIN) {
            lCrosstalkFront = DSBVOLUME_MIN;
        } else if (lCrosstalkFront > 0) {
            lCrosstalkFront = 0;
        }
        lCrosstalkBack = m_pSettings->m_p3dResults->lDirectLevel +
                         m_pSettings->m_p3dResults->lBackVolume + lSourceVolume;
        if (lCrosstalkBack < DSBVOLUME_MIN) {
            lCrosstalkBack = DSBVOLUME_MIN;
        } else if (lCrosstalkBack > 0) {
            lCrosstalkBack = 0;
        }
        lCenter = m_pSettings->m_p3dResults->lDirectLevel +
                  m_pSettings->m_p3dResults->lCenterVolume +
                  m_pSettings->m_p3dResults->lFrontVolume + lSourceVolume;
        if (lCenter < DSBVOLUME_MIN) {
            lCenter = DSBVOLUME_MIN;
        } else if (lCenter > 0) {
            lCenter = 0;
        }
        lReverb = m_pSettings->m_p3dResults->lRoomLevel + lSourceVolume;
        if (lReverb < DSBVOLUME_MIN) {
            lReverb = DSBVOLUME_MIN;
        } else if (lReverb > 0) {
            lReverb = 0;
        }
        f3d = TRUE;
    }
    DWORD dwBinsPerVoice = m_pSettings->m_dwMixBinCount / m_bVoiceCount;
    for (DWORD i = 0; i < m_bVoiceCount; i++) {
        // convert attenuation from hundredths of a decibel to 64ths of a
        // decibel
        DWORD adwLevels[DSMIXBIN_ASSIGNMENT_MAX];
        for (DWORD j = 0; j < DSMIXBIN_ASSIGNMENT_MAX; j++) {
            if (j >= i * dwBinsPerVoice && j < (i + 1) * dwBinsPerVoice) {
                adwLevels[j] =
                    -(m_pSettings
                          ->m_alMixBinVolumes[m_pSettings->m_abMixBins[j]] +
                      m_pSettings->m_lVolume);
                if (f3d) {
                    switch (m_pSettings->m_abMixBins[j]) {
                    case DSMIXBIN_FRONT_CENTER:
                        adwLevels[j] -= lCenter;
                        break;
                    case DSMIXBIN_XTLK_FRONT_LEFT:
                    case DSMIXBIN_XTLK_FRONT_RIGHT:
                        adwLevels[j] -= lCrosstalkFront;
                        break;
                    case DSMIXBIN_XTLK_BACK_LEFT:
                    case DSMIXBIN_XTLK_BACK_RIGHT:
                        adwLevels[j] -= lCrosstalkBack;
                        break;
                    case DSMIXBIN_I3DL2:
                        adwLevels[j] -= lReverb;
                        break;
                    default:
                        adwLevels[j] -= lSourceVolume;
                        break;
                    }
                }
                // @bug arithmetic: volumes that add up to more than 0 make an
                // attenuation below 0, which wraps, and the bin is silent
                adwLevels[j] = adwLevels[j] * 64 / 100;
                if (adwLevels[j] > MCPX_ATTENUATION_MAX) {
                    adwLevels[j] = MCPX_ATTENUATION_MAX;
                }
            } else {
                adwLevels[j] = MCPX_ATTENUATION_MAX;
            }
        }
        // each register takes two of the first six bins whole, and four bits
        // each of the last two, the low ones first
        pVolumes->adwVolumeA[i] =
            adwLevels[1] << 20 | (adwLevels[7] & 0xf) << 16 |
            (adwLevels[0] & 0xfff) << 4 | (adwLevels[6] & 0xf);
        pVolumes->adwVolumeB[i] =
            adwLevels[3] << 20 | (adwLevels[7] & 0xf0) << 12 |
            (adwLevels[2] & 0xfff) << 4 | (adwLevels[6] >> 4 & 0xf);
        pVolumes->adwVolumeC[i] =
            adwLevels[5] << 20 | (adwLevels[7] & 0xf00) << 8 |
            (adwLevels[4] & 0xfff) << 4 | (adwLevels[6] >> 8 & 0xf);
    }
}

void CMcpxVoice::GetPitch(DWORD *pdwPitch)
{
    LONG lPitch;
    if (m_pSettings->m_dwFlags & VOICE_MIXES) {
        lPitch = 0;
    } else {
        lPitch = m_pSettings->m_lPitch;
        if (m_pSettings->m_p3dResults &&
            (m_pSettings->m_dwFlags & VOICE_APPLY_RESULTS)) {
            lPitch += m_pSettings->m_p3dResults->lDopplerPitch;
        }
        CDirectSoundBuffer *pOutputBuffer = m_pSettings->m_pOutputBuffer;
        if (pOutputBuffer && pOutputBuffer->m_pBuffer) {
            CMcpxBuffer *pOutput = pOutputBuffer->m_pBuffer;
            lPitch += pOutput->m_pBufferSettings->m_lPitch;
            if (pOutput->m_pBufferSettings->m_p3dResults) {
                lPitch +=
                    pOutput->m_pBufferSettings->m_p3dResults->lDopplerPitch;
            }
        }
        if (lPitch < PITCH_MIN) {
            lPitch = PITCH_MIN;
        } else if (lPitch > PITCH_MAX) {
            lPitch = PITCH_MAX;
        }
    }
    *pdwPitch = lPitch << 16;
}

void CMcpxVoice::GetAntecedent(BYTE *pbList, CMcpxVoice **ppPrevious)
{
    CDirectSoundBuffer *pOutputBuffer = m_pSettings->m_pOutputBuffer;
    if (pOutputBuffer && pOutputBuffer->m_pBuffer &&
        (pOutputBuffer->m_pBuffer->m_pSettings->m_dwFlags & VOICE_SUBMIX)) {
        CMcpxVoice *pOutput = pOutputBuffer->m_pBuffer;
        *pbList = MCPX_LIST_MIX;
        if (&m_pApu->m_alstVoices[MCPX_LIST_MIX] == pOutput->m_leApu.Blink) {
            *ppPrevious = 0;
        } else {
            *ppPrevious =
                CONTAINING_RECORD(pOutput->m_leApu.Blink, CMcpxVoice, m_leApu);
        }
    } else if (m_pSettings->m_dwFlags & VOICE_MIXES) {
        *pbList = MCPX_LIST_MIX;
        *ppPrevious = 0;
    } else if (m_pSettings->m_dwFlags & VOICE_3D) {
        *pbList = MCPX_LIST_3D;
        *ppPrevious = 0;
    } else {
        *pbList = MCPX_LIST_2D;
        *ppPrevious = 0;
    }
}

// the list's current and next registers may name one of the voice's hardware
// voices, and must then move on to what follows the voice. past the list's end,
// current takes MCPX_NO_VOICE, and next the list's first
void CMcpxVoice::LeaveList(BOOL fQueueTurn)
{
    DWORD dwTop = MCPX_REG(voice_list_registers[m_bList].dwTop);
    DWORD dwCurrent = MCPX_REG(voice_list_registers[m_bList].dwCurrent);
    DWORD dwNext = MCPX_REG(voice_list_registers[m_bList].dwNext);
    CMcpxVoice *pPrevious;
    DWORD dwPrevious;
    if (&m_pApu->m_alstVoices[m_bList] == m_leApu.Blink) {
        pPrevious = 0;
        dwPrevious = MCPX_NO_VOICE;
    } else {
        pPrevious = CONTAINING_RECORD(m_leApu.Blink, CMcpxVoice, m_leApu);
        dwPrevious = pPrevious->m_awVoices[pPrevious->m_bVoiceCount - 1];
    }
    CMcpxVoice *pNext;
    DWORD dwFollowing;
    if (&m_pApu->m_alstVoices[m_bList] == m_leApu.Flink) {
        pNext = 0;
        dwFollowing = MCPX_NO_VOICE;
    } else {
        pNext = CONTAINING_RECORD(m_leApu.Flink, CMcpxVoice, m_leApu);
        dwFollowing = pNext->m_awVoices[0];
    }
    if (pPrevious) {
        DWORD dwLink = MCPX_VOICES[dwPrevious].dwPitchLink;
        MCPX_VOICES[dwPrevious].dwPitchLink =
            (dwLink & 0xffff0000) | dwFollowing;
    } else {
        dwTop = dwFollowing;
        MCPX_REG(voice_list_registers[m_bList].dwTop) = dwFollowing;
    }
    BOOL fCurrent;
    BOOL fSetNext;
    DWORD i;
    for (i = 0, fCurrent = FALSE, fSetNext = FALSE; i < m_bVoiceCount; i++) {
        if (dwCurrent == m_awVoices[i]) {
            fCurrent = TRUE;
        }
        if (dwNext == m_awVoices[i]) {
            fSetNext = TRUE;
        }
        DWORD dwLink = MCPX_VOICES[m_awVoices[i]].dwPitchLink;
        MCPX_VOICES[m_awVoices[i]].dwPitchLink =
            (dwLink & 0xffff0000) | m_awVoices[i];
    }
    if (fCurrent) {
        if (pNext) {
            DWORD dwNextFirst = dwFollowing;
            dwFollowing = MCPX_VOICES[dwNextFirst].dwPitchLink;
            dwFollowing &= 0xffff;
            dwCurrent = dwNextFirst;
            if (dwFollowing == MCPX_NO_VOICE) {
                dwFollowing = dwTop;
            }
        } else {
            dwCurrent = MCPX_NO_VOICE;
            dwFollowing = dwTop;
        }
        MCPX_REG(voice_list_registers[m_bList].dwCurrent) = dwCurrent;
        fSetNext = TRUE;
    } else if (fSetNext && !pNext) {
        dwFollowing = dwTop;
    }
    if (fSetNext) {
        MCPX_REG(voice_list_registers[m_bList].dwNext) = dwFollowing;
    }
    dsound_list_remove(&m_leApu);
    m_bList = MCPX_LIST_NONE;
    if (m_wFlags & MCPX_VOICE_STOPPING) {
        dsound_word_and(&m_wFlags, ~MCPX_VOICE_STOPPING);
    } else {
        m_Notifier.m_paNotifications[VOICE_NOTIFY_ENDED].bStatus =
            NOTIFICATION_SIGNALED;
        if (fQueueTurn) {
            dsound_list_insert_tail(&m_pApu->m_lstWork, &m_leWork);
            m_pApu->m_lInterrupts |= MCPX_INTERRUPT_VOICES;
            KeInsertQueueDpc(&m_pApu->m_dpcInterrupt, 0, 0);
        }
    }
}

void CMcpxVoice::ForceStop()
{
    AutoIrql irql;
    voice_forced_stop_count++;
    BOOL fHeld = m_pApu->HoldVoiceProcessor(TRUE);
    if ((m_wFlags & MCPX_VOICE_STOPPING_BITS) == MCPX_VOICE_STOPPING_BITS) {
        LeaveList(FALSE);
    }
    if (fHeld) {
        m_pApu->HoldVoiceProcessor(FALSE);
    }
    ServiceVoice();
}

void CMcpxVoice::ReleaseEnvelopes()
{
    AutoIrql irql;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        dsound_word_or(&m_wFlags, MCPX_VOICE_RELEASED);
        m_dwFormat &= ~MCPX_FORMAT_PERSIST;
        MCPX_VP_WAIT(m_bVoiceCount * 3);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
            MCPX_VP_REG(PIO_VOICE_RELEASE) = m_awVoices[i];
        }
    }
}

void CMcpxVoice::CheckStop()
{
    LARGE_INTEGER liNow;
    KeQuerySystemTime(&liNow);
    if ((m_wFlags & MCPX_VOICE_STOPPING_BITS) == MCPX_VOICE_STOPPING_BITS) {
        if (liNow.QuadPart >= m_liStopped.QuadPart + STOP_TIMEOUT) {
            ForceStop();
        }
    } else {
        CancelScheduledEvent(VOICE_EVENT_CHECK_STOP);
    }
}

HRESULT CMcpxVoice::SetPause(DWORD dwFlags)
{
    HRESULT hr = DS_OK;
    AutoIrql irql;
    dwFlags &= MCPX_VOICE_PAUSES;
    if ((m_wFlags & MCPX_VOICE_PAUSES) != dwFlags) {
        if ((dwFlags & MCPX_VOICE_SYNCH_PAUSED) !=
            (m_wFlags & MCPX_VOICE_SYNCH_PAUSED)) {
            if (dwFlags & MCPX_VOICE_SYNCH_PAUSED) {
                hr = m_pApu->ReserveVoices(this);
            } else {
                m_pApu->UnreserveVoices(this);
            }
        }
        if (((m_wFlags & MCPX_VOICE_PAUSES) != 0) != (dwFlags != 0) &&
            (m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
            DWORD dwPause = dwFlags ? MCPX_PAUSE_ON : 0;
            MCPX_VP_WAIT(m_bVoiceCount);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                // @hack redundant: dwPause's low half cleared, which is 0
                MCPX_VP_REG(PIO_VOICE_PAUSE) =
                    (dwPause & 0xffff0000) | m_awVoices[i];
            }
        }
        dsound_word_and(&m_wFlags, ~MCPX_VOICE_PAUSES);
        // @bug logic: a failed ReserveVoices still sets the pause bits.
        // clearing MCPX_VOICE_SYNCH_PAUSED later releases voices that were
        // never reserved. m_dwReservedVoices can undercount or wrap below zero,
        // causing ReserveVoices to reject valid requests
        dsound_word_or(&m_wFlags, dwFlags);
    }
    return hr;
}

void CMcpxVoice::CommitHrtf(Voice3d *p3d, Results3d *pResults)
{
    AutoIrql irql;
    // @hack redundant: the settings' pointers tested before they are taken
    if (!p3d && m_pSettings->m_p3d) {
        p3d = m_pSettings->m_p3d;
    }
    if (!pResults && m_pSettings->m_p3dResults) {
        pResults = m_pSettings->m_p3dResults;
    }
    const BYTE *apbHrir[2];
    if (pResults && (!p3d || p3d->Source.dwMode != DS3DMODE_DISABLE)) {
        dsound_hrtf_call_hrir_pair(pResults->flAzimuth, pResults->flElevation,
                                   (speaker_config & SPEAKER_LAYOUT) ==
                                           DSSPEAKER_SURROUND ||
                                       (speaker_config & DSSPEAKER_ENABLE_AC3),
                                   apbHrir);
    } else {
        apbHrir[0] = apbHrir[1] = default_hrir;
    }
    // hardware voice n has slots 2n and 2n + 1
    DWORD dwSlot = m_awVoices[0] * 2 + m_bNextHrir;
    m_bNextHrir = !m_bNextHrir;
    MCPX_VP_WAIT_BYTES((HRIR_WORDS + 4) * sizeof(DWORD));
    MCPX_VP_REG(PIO_SET_CURRENT_HRTF_ENTRY) = dwSlot & 0xffff;
    int i;
    for (i = 0; i < HRIR_WORDS; i++) {
        MCPX_VP_REG(PIO_SET_HRIR + i * sizeof(DWORD)) =
            apbHrir[1][i * 2 + 1] << 24 | apbHrir[0][i * 2 + 1] << 16 |
            apbHrir[1][i * 2] << 8 | apbHrir[0][i * 2];
    }
    DWORD dwLast = (apbHrir[1][i * 2] << 8) | apbHrir[0][i * 2];
    // use the delay from the first HRIR for nonnegative azimuth. for negative
    // azimuth, negate the delay from the second HRIR
    DWORD dwDelay;
    if (pResults) {
        dwDelay = pResults->flAzimuth >= 0.0F ? apbHrir[0][HRIR_BYTES - 1]
                                              : -apbHrir[1][HRIR_BYTES - 1];
    } else {
        dwDelay = 0;
    }
    MCPX_VP_REG(PIO_SET_HRIR_X) = (dwDelay << HRIR_DELAY_SHIFT) | dwLast;
    MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[0];
    MCPX_VP_REG(PIO_SET_VOICE_TAR_HRTF) = dwSlot & 0xffff;
}

HRESULT CMcpxVoice::CommitFilter(const DSFILTERDESC *pFilterDesc)
{
    AutoIrql irql;
    DSFILTERDESC desc;
    if (pFilterDesc) {
        desc = *pFilterDesc;
    } else {
        // @hack type: desc.dwMode comes from byte 2 of m_dwMisc, and
        // adwCoefficients[1] and adwCoefficients[3] come from the high WORD of
        // m_dwFilterA and m_dwFilterB. shifts can extract all three values
        desc.dwMode = ((BYTE *)&m_dwMisc)[2] & 3;
        desc.dwQCoefficient = (m_dwMisc >> MCPX_MISC_Q_SHIFT) & 7;
        desc.adwCoefficients[0] = m_dwFilterA & 0xffff;
        desc.adwCoefficients[1] = ((WORD *)&m_dwFilterA)[1];
        desc.adwCoefficients[2] = m_dwFilterB & 0xffff;
        desc.adwCoefficients[3] = ((WORD *)&m_dwFilterB)[1];
    }
    if ((m_pSettings->m_dwFlags & VOICE_3D) &&
        desc.dwMode == DSFILTER_MODE_BYPASS) {
        desc.dwMode = DSFILTER_MODE_MULTI;
    }
    m_dwMisc = (m_dwMisc & ~MCPX_MISC_FILTER) |
               (desc.dwQCoefficient & 7) << MCPX_MISC_Q_SHIFT |
               (desc.dwMode & 3) << MCPX_MISC_MODE_SHIFT;
    m_dwFilterA =
        (desc.adwCoefficients[1] << 16) | (desc.adwCoefficients[0] & 0xffff);
    if (m_pSettings->m_p3dResults &&
        (m_pSettings->m_dwFlags & VOICE_APPLY_RESULTS)) {
        m_dwFilterB = m_pSettings->m_p3dResults->lDirectFilter & 0xffff;
        m_dwFilterB =
            (m_pSettings->m_p3dResults->lRoomFilter << 16) | m_dwFilterB;
    } else {
        m_dwFilterB = (desc.adwCoefficients[3] << 16) |
                      (desc.adwCoefficients[2] & 0xffff);
    }
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        MCPX_VP_WAIT(m_bVoiceCount * 6);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_MISC) = m_dwMisc;
            MCPX_VP_REG(PIO_SET_VOICE_TAR_FCA) = m_dwFilterA;
            MCPX_VP_REG(PIO_SET_VOICE_TAR_FCB) = m_dwFilterB;
            MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
        }
    }
    return DS_OK;
}

DWORD CMcpxVoice::GetPosition()
{
    AutoIrql irql;
    DWORD dwPosition = 0;
    if ((m_wFlags & MCPX_VOICE_ALLOCATED) &&
        !(MCPX_VOICES[m_awVoices[m_bVoiceCount - 1]].dwState &
          MCPX_HW_VOICE_NEW)) {
        MCPX_VP_WAIT_BYTES(3 * sizeof(DWORD));
        MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[0];
        MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
        DWORD dwSamples =
            MCPX_VOICES[m_awVoices[0]].dwPosition & MCPX_HW_VOICE_POSITION;
        MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
        dwPosition = SamplesToBytes(dwSamples);
    }
    return dwPosition;
}

void CMcpxNotifier::SetNotifications(DWORD dwFirst, DWORD dwCount)
{
    m_paNotifications =
        (McpxNotification *)apu_memory[MCPX_BLOCK_NOTIFICATIONS].pvBase +
        dwFirst;
    m_dwCount = dwCount;
    Reset();
}

void CMcpxNotifier::SetVoice(WORD wVoice)
{
    SetNotifications(wVoice * VOICE_NOTIFICATIONS + VOICE_FIRST_NOTIFICATION,
                     VOICE_NOTIFICATIONS);
}

HRESULT CMcpxVoice::AllocateHardwareVoices()
{
    HRESULT hr = DS_OK;
    AutoIrql irql;
    if (!(m_wFlags & MCPX_VOICE_ALLOCATED)) {
        hr = m_pApu->AllocateVoices(this);
        if (SUCCEEDED(hr)) {
            m_Notifier.SetVoice(m_awVoices[0]);
            dsound_word_or(&m_wFlags, MCPX_VOICE_ALLOCATED);
            DWORD dwMixBins;
            GetMixBins(&dwMixBins, &m_dwFormat);
            VoiceVolumes volumes;
            GetVolumes(&volumes);
            DWORD dwPitch;
            GetPitch(&dwPitch);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                MCPX_VP_WAIT_BYTES(18 * sizeof(DWORD));
                MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
                MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
                MCPX_VP_REG(PIO_SET_VOICE_CFG_MISC) = m_dwMisc;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_ENV0) = m_dwEnvelope0;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_ENVA) = m_dwEnvelopeA;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_ENV1) = m_dwEnvelope1;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_ENVF) = m_dwEnvelopeF;
                MCPX_VP_REG(0x350) = unk_2c;
                MCPX_VP_REG(PIO_SET_VOICE_LFO_ENV) = m_dwLfoEnvelope;
                MCPX_VP_REG(0x370) = unk_34;
                MCPX_VP_REG(PIO_SET_VOICE_TAR_FCA) = m_dwFilterA;
                MCPX_VP_REG(PIO_SET_VOICE_TAR_FCB) = m_dwFilterB;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_VBIN) = dwMixBins;
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_PITCH) = dwPitch;
                MCPX_VP_REG(PIO_SET_VOICE_TAR_HRTF) = MCPX_NO_HRIR;
            }
            if (m_pSettings->m_dwFlags & VOICE_3D) {
                CommitHrtf(0, 0);
            }
        }
    }
    return hr;
}

HRESULT CMcpxVoice::CommitMixBins()
{
    AutoIrql irql;
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        DWORD dwMixBins;
        GetMixBins(&dwMixBins, &m_dwFormat);
        VoiceVolumes volumes;
        GetVolumes(&volumes);
        MCPX_VP_WAIT(m_bVoiceCount * 8);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_VBIN) = dwMixBins;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
        }
    }
    return DS_OK;
}

HRESULT CMcpxVoice::CommitVolume()
{
    AutoIrql irql;
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        VoiceVolumes volumes;
        GetVolumes(&volumes);
        MCPX_VP_WAIT(m_bVoiceCount * 6);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
            MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
        }
    }
    return DS_OK;
}

HRESULT CMcpxVoice::CommitPitch()
{
    AutoIrql irql;
    if (m_pSettings->m_dwFlags & VOICE_MIXES) {
        for (LIST_ENTRY *pEntry = m_lstSources.Flink; pEntry != &m_lstSources;
             pEntry = pEntry->Flink) {
            CONTAINING_RECORD(pEntry, CMcpxVoice, m_leSource)->CommitPitch();
        }
    } else if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        DWORD dwPitch;
        GetPitch(&dwPitch);
        MCPX_VP_WAIT(m_bVoiceCount * 2);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_SET_VOICE_TAR_PITCH) = dwPitch;
        }
    }
    return DS_OK;
}

void CMcpxVoice::WaitForStop()
{
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        while (m_wFlags & MCPX_VOICE_STOPPING) {
            CheckStop();
        }
    }
}

void CMcpxVoice::Commit3dResults()
{
    if (m_pSettings->m_p3dResults->dwFlags & RESULT_VOLUMES) {
        CommitVolume();
    }
    if (m_pSettings->m_p3dResults->dwFlags & RESULT_DOPPLER_PITCH) {
        CommitPitch();
    }
    if (m_pSettings->m_p3dResults->dwFlags & RESULT_ANGLES) {
        CommitHrtf(0, 0);
    }
    if (m_pSettings->m_p3dResults->dwFlags & RESULT_FILTERS) {
        CommitFilter(0);
    }
    m_pSettings->m_p3dResults->dwFlags = 0;
}

CMcpxVoice::CMcpxVoice(CMcpxApu *pApu, CDirectSoundVoiceSettings *pSettings)
{
    m_pApu = (CMcpxApu *)dsound_add_ref(pApu);
    m_pSettings = (CDirectSoundVoiceSettings *)dsound_add_ref(pSettings);
    InitializeListHead(&m_leApu);
    InitializeListHead(&m_leWork);
    InitializeListHead(&m_leSource);
    InitializeListHead(&m_lstSources);
    m_bList = MCPX_LIST_NONE;
    for (DWORD i = 0; i < VOICE_HW_VOICES; i++) {
        m_awVoices[i] = MCPX_NO_VOICE;
    }
}

void CMcpxVoice::Stop(BOOL fWait)
{
    Irql irql;
    SetPause(m_wFlags & ~MCPX_VOICE_SYNCH_PAUSED);
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        irql.Raise();
        m_pApu->m_dwBusy++;
        dsound_word_and(&m_wFlags, MCPX_VOICE_KEPT_BY_STOP);
        m_dwFormat &= ~(MCPX_FORMAT_LOOP | MCPX_FORMAT_PERSIST);
        if (m_bList < MCPX_LISTS) {
            dsound_word_or(&m_wFlags, MCPX_VOICE_STOPPING);
            MCPX_VP_WAIT(m_bVoiceCount * 3);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
                MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
                MCPX_VP_REG(PIO_VOICE_OFF) = m_awVoices[i];
            }
        }
        m_pApu->m_dwBusy--;
        KeQuerySystemTime(&m_liStopped);
        if (!fWait) {
            ScheduleEvent(VOICE_EVENT_CHECK_STOP, 0, 0);
        }
        // a submix stops with the last of its sources
        CDirectSoundBuffer *pOutputBuffer = m_pSettings->m_pOutputBuffer;
        if (pOutputBuffer && pOutputBuffer->m_pBuffer &&
            (pOutputBuffer->m_pBuffer->m_pBufferSettings->m_dwFlags &
             VOICE_SUBMIX)) {
            // @hack spelling: a goto skips the stop once the loop finds a
            // playing source. a flag and a break can express the same exit
            for (LIST_ENTRY *pEntry =
                     pOutputBuffer->m_pBuffer->m_lstSources.Flink;
                 pEntry != &pOutputBuffer->m_pBuffer->m_lstSources;
                 pEntry = pEntry->Flink) {
                if ((CONTAINING_RECORD(pEntry, CMcpxVoice, m_leSource)
                         ->m_wFlags &
                     MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
                    goto Lower;
                }
            }
            pOutputBuffer->m_pBuffer->StopBuffer(0);
        }
    Lower:
        irql.Lower();
    } else if (!(m_wFlags & MCPX_VOICE_STOPPING)) {
        CancelScheduledEvent(VOICE_EVENT_CHECK_STOP);
    }
    if (fWait) {
        WaitForStop();
    }
}

void CMcpxVoice::Commit3dSettings()
{
    AutoFpState fp;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        dsound_calculate_3d_geometry(&m_pApu->m_pSettings->m_3dListener,
                                     &m_pSettings->m_p3d->Source);
        dsound_calculate_3d(
            &m_pApu->m_pSettings->m_3dListener, &m_pSettings->m_p3d->Source,
            &m_pApu->m_pSettings->m_I3dl2Listener, &m_pSettings->m_p3d->I3dl2,
            m_pSettings->m_p3dResults);
        m_pSettings->m_p3d->Source.dwFlags = 0;
        m_pSettings->m_p3d->I3dl2.dwFlags = 0;
        Commit3dResults();
    }
}

HRESULT CMcpxVoice::Disconnect()
{
    AutoIrql irql;
    if (m_pSettings->m_pOutputBuffer &&
        m_pSettings->m_pOutputBuffer->m_pBuffer) {
        if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
            Stop(FALSE);
        }
        dsound_list_remove(&m_leSource);
        if (m_wFlags & MCPX_VOICE_ALLOCATED) {
            DWORD dwMixBins;
            GetMixBins(&dwMixBins, &m_dwFormat);
            VoiceVolumes volumes;
            GetVolumes(&volumes);
            DWORD dwPitch;
            GetPitch(&dwPitch);
            MCPX_VP_WAIT(m_bVoiceCount * 9);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
                MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_VBIN) = dwMixBins;
                MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
                MCPX_VP_REG(PIO_SET_VOICE_TAR_PITCH) = dwPitch;
                MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
            }
        }
    }
    return DS_OK;
}

void CMcpxVoice::Start()
{
    Irql irql;
    if (m_wFlags & MCPX_VOICE_PLAYING) {
        return;
    }
    WaitForStop();
    dsound_word_or(&m_wFlags, MCPX_VOICE_PLAYING);
    if (m_pSettings->m_dwFlags & DSBCAPS_CTRL3D) {
        Commit3dSettings();
    }
    CDirectSoundBuffer *pOutputBuffer = m_pSettings->m_pOutputBuffer;
    if (pOutputBuffer && pOutputBuffer->m_pBuffer &&
        (pOutputBuffer->m_pBuffer->m_pBufferSettings->m_dwFlags &
         VOICE_SUBMIX)) {
        pOutputBuffer->m_pBuffer->PlayBuffer(0);
    }
    irql.Raise();
    MCPX_VP_WAIT_BYTES(START_FIFO_ROOM);
    m_pApu->m_dwBusy++;
    m_Notifier.Reset();
    if (m_wFlags & MCPX_VOICE_PERSIST) {
        m_dwFormat |= MCPX_FORMAT_PERSIST;
    } else {
        m_dwFormat &= ~MCPX_FORMAT_PERSIST;
    }
    BYTE bList;
    CMcpxVoice *pPrevious;
    GetAntecedent(&bList, &pPrevious);
    // insert after the last hardware voice of pPrevious or after the list head
    DWORD dwAntecedent;
    if (pPrevious) {
        dwAntecedent = pPrevious->m_awVoices[pPrevious->m_bVoiceCount - 1];
    } else {
        dwAntecedent =
            ((bList + 1) << 16 & MCPX_ANTECEDENT_LIST) | MCPX_NO_VOICE;
    }
    DWORD dwPause = (m_wFlags & MCPX_VOICE_PAUSES) ? MCPX_PAUSE_ON : 0;
    MCPX_VP_WAIT(m_bVoiceCount * 7);
    // insert each voice after the same predecessor, starting with the last
    // voice
    for (int i = m_bVoiceCount - 1; i >= 0; i--) {
        DWORD dwVoiceOn = (m_dwVoiceOn & 0xffff0000) | m_awVoices[i];
        dwPause = (dwPause & 0xffff0000) | m_awVoices[i];
        MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
        MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
        MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
        MCPX_VP_REG(PIO_SET_ANTECEDENT_VOICE) = dwAntecedent;
        MCPX_VP_REG(PIO_VOICE_ON) = dwVoiceOn;
        MCPX_VP_REG(PIO_VOICE_PAUSE) = dwPause;
        MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
    }
    if (pPrevious) {
        dsound_list_insert_head(&pPrevious->m_leApu, &m_leApu);
    } else {
        dsound_list_insert_head(&m_pApu->m_alstVoices[bList], &m_leApu);
    }
    m_bList = bList;
    MCPX_VP_WAIT_BYTES(START_FIFO_ROOM);
    m_pApu->m_dwBusy--;
    irql.Lower();
    // @hack redundant: a read of m_wFlags that nothing uses
    (void)m_wFlags;
}

CMcpxVoice::~CMcpxVoice()
{
#ifndef NGB_ARM64
    // the port's voices have no output buffer and hold no hardware voices
    Disconnect();
#endif
    RELEASE(m_pSettings);
    RELEASE(m_pApu);
}
