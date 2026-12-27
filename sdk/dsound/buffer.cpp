// APU buffer mapping, playback position and event notifications

#include <dsound.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/apu.h"
#include "dsound/buffer.h"
#include "dsound/core.h"
#include "dsound/guard.h"
#include "dsound/heap.h"
#include "dsound/ref_count.h"
#include "dsound/settings.h"
#include "dsound/voice.h"

// the write cursor leads playback by this many samples or one block, whichever
// is longer
#define WRITE_LEAD_SAMPLES 32
// last sample of the initial silent loop in PlayFrom
#define SILENT_LOOP_END 32
#define HW_VOICE_CHANNELS 2 // the most a hardware voice plays

// the bits of a buffer playing its loop
#define BUFFER_LOOPING_BITS (MCPX_VOICE_PLAYING_BITS | MCPX_VOICE_LOOPING)

// @asm operand: modify the word directly in memory. the compiler loads a
// volatile word into a register before changing it
void __fastcall dsound_word_or(volatile WORD *pwFlags, WORD wMask)
{
    // clang-format off
    __asm {
        or word ptr [ecx], dx
    }
    // clang-format on
}

void CMcpxBuffer::SetBufferBase(DWORD dwOffset)
{
    AutoIrql irql;
    DWORD dwEntry;
    DWORD dwByte;
    if (m_pBufferSettings->m_dwFlags & VOICE_PLAYS_INPUT) {
        // dwOffset is always 0 here
        dwByte = (DWORD)m_pBufferSettings->m_pbBufferData & (PAGE_SIZE - 1);
        dwEntry = MCPX_SGE_MIXBINS;
    } else {
        dwOffset += (DWORD)m_pBufferSettings->m_pbBufferData & (PAGE_SIZE - 1);
        dwEntry = m_pSgeRun->wIndex + dwOffset / PAGE_SIZE;
        dwByte = dwOffset & (PAGE_SIZE - 1);
    }
    m_dwBufferBase = dwEntry * PAGE_SIZE | dwByte;
}

void CMcpxBuffer::UnmapData()
{
    StopBuffer(0);
    WaitForStop();
    if (m_wFlags & MCPX_VOICE_MAPPED) {
        dsound_word_and(&m_wFlags, ~MCPX_VOICE_MAPPED);
        if (m_pSgeRun) {
            m_pApu->m_SgeHeap.UnmapBuffer(m_pSgeRun);
            m_pSgeRun = 0;
        }
    }
}

void CMcpxBuffer::PlayRegion(DWORD dwFlags)
{
    {
        AutoIrql irql;
        DWORD dwLoopStart;
        DWORD dwEnd;
        if (dwFlags & DSBPLAY_LOOPING) {
            m_dwFormat |= MCPX_FORMAT_LOOP;
            dwLoopStart = BytesToSamples(m_pBufferSettings->m_dwLoopStart);
            dwEnd = BytesToSamples(m_pBufferSettings->m_dwLoopStart +
                                   m_pBufferSettings->m_dwLoopLength);
            dsound_word_or(&m_wFlags, MCPX_VOICE_LOOPING);
        } else {
            m_dwFormat &= ~MCPX_FORMAT_LOOP;
            dwLoopStart = 0;
            dwEnd = BytesToSamples(m_pBufferSettings->m_dwPlayBytes);
            dsound_word_and(&m_wFlags, ~MCPX_VOICE_LOOPING);
        }
        // byte stride between the channel data of consecutive hardware voices
        DWORD dwStep =
            m_pBufferSettings->m_Format.bBitsPerSample * HW_VOICE_CHANNELS / 8;
        dwEnd--; // the hardware takes the last sample, not the one past it
        MCPX_VP_WAIT(m_bVoiceCount * 8);
        for (DWORD i = 0; i < m_bVoiceCount; i++) {
            MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
            MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
            MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_BASE) =
                m_dwBufferBase + i * dwStep;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_EBO) = dwEnd;
            MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_LBO) = dwLoopStart;
            if (dwFlags & DSBPLAY_FROMSTART) {
                MCPX_VP_REG(PIO_SET_VOICE_BUF_CBO) = 0;
            }
            MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
        }
    }
    Start();
    CancelScheduledEvent(BUFFER_EVENT_FREE_IF_IDLE);
}

void CMcpxBuffer::PlayFrom(DWORD dwPosition, DWORD dwFlags)
{
    // start the voices silent, on a short loop, and wait until the hardware
    // runs them. only then give them the region, the position and volumes
    VoiceVolumes volumes;
    // MCPX_ATTENUATION_MAX for every bin
    memset(&volumes, 0xff, sizeof(volumes));
    AutoIrql irql;
    m_dwFormat |= MCPX_FORMAT_LOOP;
    MCPX_VP_WAIT(m_bVoiceCount * 10);
    for (DWORD i = 0; i < m_bVoiceCount; i++) {
        MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
        MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
        MCPX_VP_REG(PIO_SET_VOICE_CFG_FMT) = GetVoiceFormat(i);
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
        MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_BASE) = m_dwBufferBase;
        MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_EBO) = SILENT_LOOP_END;
        MCPX_VP_REG(PIO_SET_VOICE_CFG_BUF_LBO) = 0;
        MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
    }
    irql.Lower();
    Start();
    while (MCPX_VOICES[m_awVoices[m_bVoiceCount - 1]].dwState &
           MCPX_HW_VOICE_NEW)
        ;
    PlayRegion(dwFlags);
    irql.Raise();
    GetVolumes(&volumes);
    DWORD dwSamples = BytesToSamples(dwPosition);
    MCPX_VP_WAIT(m_bVoiceCount * 7);
    for (DWORD i = 0; i < m_bVoiceCount; i++) {
        MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
        MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLA) = volumes.adwVolumeA[i];
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLB) = volumes.adwVolumeB[i];
        MCPX_VP_REG(PIO_SET_VOICE_TAR_VOLC) = volumes.adwVolumeC[i];
        MCPX_VP_REG(PIO_SET_VOICE_BUF_CBO) = dwSamples;
        MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
    }
}

HRESULT CMcpxBuffer::PauseBuffer(DWORD dwPause)
{
    AutoIrql irql;
    // @bug uninitialized: hr is set only during playback. if the buffer is
    // stopped, the game returns dwPause
    HRESULT hr;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        if (dwPause == DSBPAUSE_RESUME) {
            hr = SetPause(m_wFlags &
                          ~(MCPX_VOICE_PAUSED | MCPX_VOICE_SYNCH_PAUSED));
        } else if (dwPause == DSBPAUSE_PAUSE) {
            hr = SetPause((m_wFlags & ~MCPX_VOICE_SYNCH_PAUSED) |
                          MCPX_VOICE_PAUSED);
        } else if (dwPause == DSBPAUSE_SYNCHPLAYBACK) {
            hr = SetPause((m_wFlags & ~MCPX_VOICE_PAUSED) |
                          MCPX_VOICE_SYNCH_PAUSED);
        } else {
            hr = E_FAIL;
        }
    }
    return hr;
}

HRESULT CMcpxBuffer::GetBufferStatus(DWORD *pdwStatus)
{
    DWORD dwFlags = m_wFlags;
    if ((dwFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        if (dwFlags & MCPX_VOICE_PAUSES) {
            *pdwStatus = DSBSTATUS_PAUSED;
        } else {
            *pdwStatus = DSBSTATUS_PLAYING;
        }
        if (dwFlags & MCPX_VOICE_LOOPING) {
            *pdwStatus |= DSBSTATUS_LOOPING;
        }
    } else {
        // a stopping buffer reports playback until its voice leaves the list
        *pdwStatus =
            (dwFlags & MCPX_VOICE_STOPPING_BITS) == MCPX_VOICE_STOPPING_BITS
                ? DSBSTATUS_PLAYING
                : 0;
    }
    return DS_OK;
}

HRESULT CMcpxBuffer::GetBufferPosition(DWORD *pdwPlayCursor,
                                       DWORD *pdwWriteCursor)
{
    AutoIrql irql;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        DWORD dwPlayCursor = GetPosition();
        if (pdwPlayCursor) {
            *pdwPlayCursor = dwPlayCursor;
        }
        if (pdwWriteCursor) {
            DWORD dwLead = SamplesToBytes(WRITE_LEAD_SAMPLES);
            if (dwLead < m_pBufferSettings->m_Format.dwBlockAlign) {
                dwLead = m_pBufferSettings->m_Format.dwBlockAlign;
            }
            *pdwWriteCursor = dwPlayCursor + dwLead;
            if ((m_wFlags & MCPX_VOICE_LOOPING) &&
                dwPlayCursor >= m_pBufferSettings->m_dwLoopStart &&
                dwPlayCursor < m_pBufferSettings->m_dwLoopStart +
                                   m_pBufferSettings->m_dwLoopLength) {
                // @bug logic: the modulus uses the absolute cursor position
                // instead of the distance from the loop start. this works only
                // if the loop start is a multiple of the loop length
                *pdwWriteCursor %= m_pBufferSettings->m_dwLoopLength;
                *pdwWriteCursor += m_pBufferSettings->m_dwLoopStart;
            } else {
                // @bug arithmetic: playing with no data divides by 0 here
                *pdwWriteCursor %= m_pBufferSettings->m_dwBufferBytes;
            }
        }
    } else {
        if (pdwPlayCursor) {
            *pdwPlayCursor = m_dwPosition;
        }
        if (pdwWriteCursor) {
            *pdwWriteCursor = m_dwPosition;
        }
    }
    return DS_OK;
}

BOOL CMcpxBuffer::ServiceVoice()
{
    BOOL fEnded = m_Notifier.IsSignaled(VOICE_NOTIFY_ENDED);
    if (fEnded) {
        m_Notifier.m_paNotifications[VOICE_NOTIFY_ENDED].bStatus =
            NOTIFICATION_RESET;
        Stop(FALSE);
        if (m_pBufferSettings->m_dwFlags & DSBCAPS_LOCDEFER) {
            ScheduleEvent(BUFFER_EVENT_FREE_IF_IDLE, 0, 0);
        }
    }
    return fEnded;
}

void CMcpxBuffer::SignalNotifications(DWORD dwPosition, BOOL fSignal)
{
    while (m_dwNextNotify < m_pBufferSettings->m_dwNotifyCount) {
        DSBPOSITIONNOTIFY *pNotify =
            &m_pBufferSettings->m_paNotifies[m_dwNextNotify];
        if (pNotify->dwOffset == DSBPN_OFFSETSTOP ||
            pNotify->dwOffset >= dwPosition) {
            break;
        }
        if (fSignal) {
            NtSetEvent(pNotify->hEventNotify, 0);
        }
        m_dwNextNotify++;
    }
    m_dwNotifyPosition = dwPosition;
}

void CMcpxBuffer::SignalStopNotifications()
{
    // the notifications are sorted, so DSBPN_OFFSETSTOP's are the last
    for (DWORD i = m_pBufferSettings->m_dwNotifyCount; i > 0; i--) {
        if (m_pBufferSettings->m_paNotifies[i - 1].dwOffset !=
            DSBPN_OFFSETSTOP) {
            break;
        }
        NtSetEvent(m_pBufferSettings->m_paNotifies[i - 1].hEventNotify, 0);
    }
}

BOOL CMcpxBuffer::ScheduleEvent(DWORD dwEvent, REFERENCE_TIME rtTime,
                                DWORD dwParam)
{
    McpxEvent *pEvent = &m_aEvents[dwEvent];
    pEvent->liTime.QuadPart = rtTime;
    pEvent->dwParam = dwParam;
    return m_pApu->PostEvent(pEvent);
}

void CMcpxBuffer::CancelScheduledEvent(DWORD dwEvent)
{
    m_pApu->CancelEvent(&m_aEvents[dwEvent]);
}

CMcpxBuffer::CMcpxBuffer(CMcpxApu *pApu, CDirectSoundBufferSettings *pSettings)
    : CMcpxVoice(pApu, pSettings)
{
    m_pBufferSettings = (CDirectSoundBufferSettings *)dsound_add_ref(pSettings);
    for (DWORD i = 0; i < BUFFER_EVENTS; i++) {
        m_aEvents[i].dwEvent = i;
        InitializeListHead(&m_aEvents[i].le);
        m_aEvents[i].pVoice = this;
    }
    m_aEvents[VOICE_EVENT_CHECK_STOP].dwFlags |= EVENT_WORK | EVENT_REPEAT;
    m_aEvents[BUFFER_EVENT_FREE_IF_IDLE].dwFlags |= EVENT_WORK | EVENT_REPEAT;
    m_aEvents[BUFFER_EVENT_NOTIFY].dwFlags |= EVENT_WORK | EVENT_REPEAT;
}

HRESULT CMcpxBuffer::MapData()
{
    HRESULT hr = DS_OK;
    if (!(m_wFlags & MCPX_VOICE_MAPPED)) {
        dsound_word_or(&m_wFlags, MCPX_VOICE_MAPPED);
        m_pSgeRun =
            m_pApu->m_SgeHeap.MapBuffer(m_pBufferSettings->m_pbBufferData,
                                        m_pBufferSettings->m_dwBufferBytes);
        if (!m_pSgeRun) {
            hr = E_OUTOFMEMORY;
        }
        if (SUCCEEDED(hr)) {
            SetBufferBase(m_pBufferSettings->m_dwPlayStart);
        } else {
            UnmapData();
        }
    }
    return hr;
}

void CMcpxBuffer::MapInputData()
{
    if (m_wFlags & MCPX_VOICE_MAPPED) {
        return;
    }
    dsound_word_or(&m_wFlags, MCPX_VOICE_MAPPED);
    DWORD dwBytes = SamplesToBytes(MIXBIN_SAMPLES);
    m_pBufferSettings->SetBufferMemory(
        (BYTE *)apu_memory[MCPX_BLOCK_MIXBINS].pvBase +
            (m_pBufferSettings->m_dwInputMixBin - DSMIXBIN_FXSEND_0) * dwBytes,
        dwBytes);
    SetBufferBase(m_pBufferSettings->m_dwPlayStart);
}

void CMcpxBuffer::ServiceNotifications()
{
    if (!m_pBufferSettings->m_dwNotifyCount) {
        return;
    }
    DWORD dwStart;
    DWORD dwEnd;
    if (m_dwFormat & MCPX_FORMAT_LOOP) {
        dwStart = m_pBufferSettings->m_dwLoopStart;
        dwEnd = dwStart + m_pBufferSettings->m_dwLoopLength;
    } else {
        dwStart = 0;
        dwEnd = m_pBufferSettings->m_dwPlayBytes;
    }
    DWORD dwPosition;
    GetBufferPosition(&dwPosition, 0);
    if (dwPosition > m_dwNotifyPosition || m_dwNotifyPosition > dwEnd) {
        SignalNotifications(dwPosition, TRUE);
    } else if (dwPosition < m_dwNotifyPosition) {
        // the play cursor has gone round the loop since the last look
        SignalNotifications(dwEnd, TRUE);
        m_dwNextNotify = 0;
        SignalNotifications(dwStart, FALSE);
        SignalNotifications(dwPosition, TRUE);
    }
    if (!(m_wFlags & (MCPX_VOICE_PLAYING | MCPX_VOICE_STOPPING))) {
        CancelScheduledEvent(BUFFER_EVENT_NOTIFY);
        SignalStopNotifications();
    }
}

HRESULT CMcpxBuffer::AllocateBuffer()
{
    HRESULT hr = AllocateHardwareVoices();
    if (FAILED(hr)) {
        return hr;
    }
    DWORD dwFlags = m_pBufferSettings->m_dwFlags;
    if (dwFlags & DSBCAPS_MIXIN) {
        return hr;
    }
    if (dwFlags & VOICE_PLAYS_INPUT) {
        MapInputData();
    } else if (m_pBufferSettings->m_pbBufferData &&
               m_pBufferSettings->m_dwBufferBytes) {
        hr = MapData();
    }
    return hr;
}

HRESULT CMcpxBuffer::PlayBuffer(DWORD dwFlags)
{
    if (m_pBufferSettings->m_dwFlags & VOICE_MIXES) {
        dwFlags = DSBPLAY_LOOPING;
    }
    HRESULT hr = AllocateBuffer();
    if (SUCCEEDED(hr)) {
        if ((dwFlags & DSBPLAY_SYNCHPLAYBACK) &&
            !(m_wFlags & (MCPX_VOICE_PLAYING | MCPX_VOICE_SYNCH_PAUSED))) {
            hr = SetPause(MCPX_VOICE_SYNCH_PAUSED);
        }
        if (SUCCEEDED(hr)) {
            if (m_pBufferSettings->m_dwFlags & DSBCAPS_MIXIN) {
                Start();
            } else {
                DWORD dwPosition;
                if (!(dwFlags & DSBPLAY_FROMSTART) &&
                    !(m_wFlags & (MCPX_VOICE_PLAYING | MCPX_VOICE_PAUSES))) {
                    dwPosition = m_dwPosition;
                } else {
                    dwPosition = 0;
                }
                m_dwPosition = 0;
                if (dwPosition) {
                    PlayFrom(dwPosition, dwFlags);
                } else {
                    PlayRegion(dwFlags);
                }
                if (m_pBufferSettings->m_dwNotifyCount) {
                    ScheduleEvent(BUFFER_EVENT_NOTIFY, 0, 0);
                }
            }
        }
    }
    return hr;
}

HRESULT CMcpxBuffer::CommitLoopRegion()
{
    HRESULT hr = DS_OK;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        hr = PlayBuffer((m_wFlags & MCPX_VOICE_LOOPING) ? DSBPLAY_LOOPING : 0);
    }
    return hr;
}

HRESULT CMcpxBuffer::StopBuffer(DWORD dwFlags)
{
    HRESULT hr = DS_OK;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        if (dwFlags & DSBSTOPEX_ENVELOPE) {
            if ((dwFlags & DSBSTOPEX_RELEASEWAVEFORM) &&
                (m_wFlags & BUFFER_LOOPING_BITS) == BUFFER_LOOPING_BITS) {
                hr = PlayBuffer(0);
            }
            if (SUCCEEDED(hr)) {
                ReleaseEnvelopes();
            }
        } else {
            if (!(m_pBufferSettings->m_dwFlags & VOICE_MIXES)) {
                GetBufferPosition(&m_dwPosition, 0);
            }
            Stop(FALSE);
            ServiceNotifications();
            if (m_pBufferSettings->m_dwFlags & DSBCAPS_LOCDEFER) {
                ScheduleEvent(BUFFER_EVENT_FREE_IF_IDLE, 0, 0);
            }
        }
    }
    return hr;
}

HRESULT CMcpxBuffer::SetBufferPosition(DWORD dwPlayCursor)
{
    HRESULT hr = DS_OK;
    Irql irql;
    if ((m_wFlags & MCPX_VOICE_PLAYING_BITS) == MCPX_VOICE_PLAYING_BITS) {
        while (MCPX_VOICES[m_awVoices[m_bVoiceCount - 1]].dwState &
               MCPX_HW_VOICE_NEW)
            ;
        if ((m_wFlags & BUFFER_LOOPING_BITS) == BUFFER_LOOPING_BITS &&
            dwPlayCursor >= m_pBufferSettings->m_dwLoopStart +
                                m_pBufferSettings->m_dwLoopLength) {
            hr = PlayBuffer(0);
        }
        if (SUCCEEDED(hr)) {
            DWORD dwSamples = BytesToSamples(dwPlayCursor);
            irql.Raise();
            MCPX_VP_WAIT(m_bVoiceCount * 4);
            for (DWORD i = 0; i < m_bVoiceCount; i++) {
                MCPX_VP_REG(PIO_SET_CURRENT_VOICE) = m_awVoices[i];
                MCPX_VP_REG(PIO_VOICE_LOCK) = 1;
                MCPX_VP_REG(PIO_SET_VOICE_BUF_CBO) = dwSamples;
                MCPX_VP_REG(PIO_VOICE_LOCK) = 0;
            }
            irql.Lower();
        }
    } else {
        m_dwPosition = dwPlayCursor;
    }
    ServiceNotifications();
    return hr;
}

HRESULT CMcpxBuffer::InitializeBuffer()
{
    HRESULT hr = CMcpxVoice::InitializeVoice(FALSE);
    if (SUCCEEDED(hr) && !(m_pBufferSettings->m_dwFlags & DSBCAPS_LOCDEFER)) {
        hr = AllocateBuffer();
    }
    return hr;
}

HRESULT CMcpxBuffer::AttachData()
{
    HRESULT hr = DS_OK;
    m_dwPosition = 0;
    if (!(m_pBufferSettings->m_dwFlags & DSBCAPS_LOCDEFER)) {
        hr = AllocateBuffer();
    }
    return hr;
}

void CMcpxBuffer::FreeBuffer()
{
    StopBuffer(0);
    WaitForStop();
    for (DWORD i = 0; i < BUFFER_EVENTS; i++) {
        if (m_aEvents[i].dwFlags & EVENT_WORK) {
            CancelScheduledEvent(i);
        }
    }
    UnmapData();
    dsound_word_and(&m_wFlags, MCPX_VOICE_KEPT_BY_STOP);
    FreeHardwareVoices();
}

HRESULT CMcpxBuffer::CommitFormat()
{
    HRESULT hr;
    BOOL fAllocated = m_wFlags & MCPX_VOICE_ALLOCATED;
    if (fAllocated) {
        hr = StopBuffer(0);
        if (FAILED(hr)) {
            return hr;
        }
        WaitForStop();
        // what CMcpxVoice::CommitFormat will make of m_bVoiceCount
        BYTE bVoiceCount =
            ((m_pBufferSettings->m_Format.bChannelCount - 1) >> 1) + 1;
        if (bVoiceCount != m_bVoiceCount) {
            FreeBuffer();
        }
    }
    hr = CMcpxVoice::CommitFormat();
    if (SUCCEEDED(hr) && fAllocated) {
        hr = AllocateBuffer();
    }
    return hr;
}

HRESULT CMcpxBuffer::StopBufferEx(REFERENCE_TIME rtTimeStamp, DWORD dwFlags)
{
    HRESULT hr = DS_OK;
    if (!rtTimeStamp ||
        !ScheduleEvent(BUFFER_EVENT_STOP, rtTimeStamp, dwFlags)) {
        hr = StopBuffer(dwFlags);
    }
    return hr;
}

void CMcpxBuffer::FreeIfIdle()
{
    if (m_wFlags & MCPX_VOICE_ALLOCATED) {
        if (!(m_wFlags & (MCPX_VOICE_PLAYING | MCPX_VOICE_STOPPING))) {
            FreeBuffer();
        }
    } else {
        CancelScheduledEvent(BUFFER_EVENT_FREE_IF_IDLE);
    }
}

HRESULT CMcpxBuffer::DetachData(BOOL fData)
{
    if (!fData && (m_pBufferSettings->m_dwFlags & DSBCAPS_LOCDEFER)) {
        FreeBuffer();
    } else {
        UnmapData();
    }
    m_dwPosition = 0;
    return DS_OK;
}

void CMcpxBuffer::OnEvent(DWORD dwEvent, DWORD dwParam)
{
    switch (dwEvent) {
    case VOICE_EVENT_CHECK_STOP:
        CheckStop();
        break;
    case BUFFER_EVENT_FREE_IF_IDLE:
        FreeIfIdle();
        break;
    case BUFFER_EVENT_NOTIFY:
        ServiceNotifications();
        break;
    case BUFFER_EVENT_PLAY:
        PlayBuffer(dwParam);
        break;
    case BUFFER_EVENT_STOP:
        StopBuffer(dwParam);
        break;
    case BUFFER_EVENT_PAUSE:
        PauseBuffer(dwParam);
        break;
    }
}

CMcpxBuffer::~CMcpxBuffer()
{
    FreeBuffer();
    for (DWORD i = 0; i < BUFFER_EVENTS; i++) {
        CancelScheduledEvent(i);
    }
    RELEASE(m_pBufferSettings);
}
