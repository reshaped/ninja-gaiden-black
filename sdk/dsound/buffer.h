// a hardware buffer plays sample data or a mix bin through a range of APU
// scatter-gather entries. positions are in bytes
#ifndef DSOUND_BUFFER_H
#define DSOUND_BUFFER_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

#include "dsound/apu.h"
#include "dsound/heap.h"
#include "dsound/settings.h"
#include "dsound/voice.h"

// each event number indexes m_aEvents and supplies dwEvent.
// VOICE_EVENT_CHECK_STOP, BUFFER_EVENT_FREE_IF_IDLE and BUFFER_EVENT_NOTIFY use
// EVENT_WORK. the remaining events run at their scheduled times
enum BufferEvent {
    BUFFER_EVENT_FREE_IF_IDLE = VOICE_EVENT_CHECK_STOP + 1,
    BUFFER_EVENT_NOTIFY, // ServiceNotifications
    BUFFER_EVENT_PLAY, // PlayBuffer(dwParam). nothing posts it
    BUFFER_EVENT_STOP, // StopBuffer(dwParam)
    BUFFER_EVENT_PAUSE, // PauseBuffer(dwParam). nothing posts it
    BUFFER_EVENTS
};

// a buffer in the hardware, CDirectSoundBuffer's
class CMcpxBuffer : public CMcpxVoice
{
  public:
    // the same settings as m_pSettings, with a second reference on them
    CDirectSoundBufferSettings *m_pBufferSettings;
    McpxSgeRun *m_pSgeRun; // what maps the data, or null
    McpxEvent m_aEvents[BUFFER_EVENTS];
    // where a stopped buffer goes on from. DSBPLAY_FROMSTART and
    // DSBPLAY_SYNCHPLAYBACK start it at 0 instead
    DWORD m_dwPosition;
    DWORD m_dwNotifyPosition; // how far notifications have been signaled
    DWORD m_dwNextNotify; // the index of the next notification to signal
    // hardware address of the play region. multiply the scatter-gather entry
    // index by PAGE_SIZE and add the byte offset within that page
    DWORD m_dwBufferBase;

    CMcpxBuffer(CMcpxApu *pApu, CDirectSoundBufferSettings *pSettings);
    ~CMcpxBuffer();

    // these override CMcpxVoice methods. for buffers with hardware voices,
    // CommitFormat stops playback and can fail like AllocateBuffer. no caller
    // uses CommitFormat on such a buffer
    HRESULT CommitFormat();
    BOOL ServiceVoice();
    BOOL ScheduleEvent(DWORD dwEvent, REFERENCE_TIME rtTime, DWORD dwParam);
    void CancelScheduledEvent(DWORD dwEvent);
    void OnEvent(DWORD dwEvent, DWORD dwParam);

    // initialize the voice, then call AllocateBuffer unless DSBCAPS_LOCDEFER
    // is set. return any error from either step
    HRESULT InitializeBuffer();
    // allocate hardware voices and map data as needed. an empty buffer requires
    // no mapping. insufficient voices return DSERR_INVALIDCALL. a failed
    // mapping returns E_OUTOFMEMORY and leaves the voices allocated
    HRESULT AllocateBuffer();
    // stop, cancel the EVENT_WORK events, unmap the data and give the hardware
    // voices back
    void FreeBuffer();
    // FreeBuffer, unless the buffer is playing or stopping
    void FreeIfIdle();
    // map the data, unless it is mapped. it fails with E_OUTOFMEMORY, and the
    // data is then unmapped
    HRESULT MapData();
    // make the input mix bin's samples the buffer's data
    void MapInputData();
    // stop the buffer, wait until it has stopped, and unmap the data
    void UnmapData();
    // set m_dwBufferBase for byte dwOffset of the data
    void SetBufferBase(DWORD dwOffset);
    // call DetachData before changing the data and AttachData afterward. fData
    // indicates whether the buffer will have data after the change. the buffer
    // stays stopped at zero. DetachData returns DS_OK. AttachData can fail like
    // AllocateBuffer
    HRESULT DetachData(BOOL fData);
    HRESULT AttachData();

    // PlayBuffer can fail in AllocateBuffer or, with DSBPLAY_SYNCHPLAYBACK, in
    // SetPause. after SetPause fails, the next play succeeds but starts paused
    // regardless of dwFlags. VOICE_MIXES buffers always loop. all other buffers
    // require data, which PlayBuffer never checks
    HRESULT PlayBuffer(DWORD dwFlags);
    // play the region once or loop with DSBPLAY_LOOPING. DSBPLAY_FROMSTART
    // resets the hardware cursor to zero. otherwise playback resumes at the
    // current position
    void PlayRegion(DWORD dwFlags);
    // PlayRegion from dwPosition
    void PlayFrom(DWORD dwPosition, DWORD dwFlags);
    // stop at once, or with DSBSTOPEX_ENVELOPE once the envelopes have
    // released. a DSBCAPS_LOCDEFER buffer that stops at once posts
    // BUFFER_EVENT_FREE_IF_IDLE
    HRESULT StopBuffer(DWORD dwFlags);
    // a stop posted for a time comes then, even if the buffer has stopped and
    // played again since
    HRESULT StopBufferEx(REFERENCE_TIME rtTimeStamp, DWORD dwFlags);
    // pause or resume a playing buffer, by a DSBPAUSE_ value. it fails as
    // SetPause does, or with E_FAIL for any other value. a buffer that isn't
    // playing returns garbage
    HRESULT PauseBuffer(DWORD dwPause);
    // make a playing buffer take the loop its settings now have
    HRESULT CommitLoopRegion();
    HRESULT GetBufferStatus(DWORD *pdwStatus);
    // asked for its write cursor, a playing buffer with no data divides by 0
    HRESULT GetBufferPosition(DWORD *pdwPlayCursor, DWORD *pdwWriteCursor);
    HRESULT SetBufferPosition(DWORD dwPlayCursor);

    // signal the notifications since the last look, and those for a stop once
    // the buffer has stopped
    void ServiceNotifications();
    // signal the notifications before dwPosition, or with fSignal FALSE only
    // pass them
    void SignalNotifications(DWORD dwPosition, BOOL fSignal);
    // signal the notifications at DSBPN_OFFSETSTOP
    void SignalStopNotifications();
};

#endif
