// CDirectSound and CDirectSoundBuffer methods hold the library lock. after APU
// shutdown they return E_FAIL. AddRef and Release return that value as the
// reference count. see dsound.h for the public entry points
#ifndef DSOUND_DIRECTSOUND_H
#define DSOUND_DIRECTSOUND_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

#include "dsound/ref_count.h"

class CDirectSoundBufferSettings;
class CDirectSoundSettings;
class CDirectSoundVoiceSettings;
class CMcpxApu;
class CMcpxBuffer;
class CMcpxVoice;

#define SILENCE_BUFFERS 4
#define SILENCE_BYTES 0x40

// the one object behind IDirectSound
class CDirectSound : public CRefCount, public IDirectSound
{
  public:
    CDirectSoundSettings *m_pSettings;
    CMcpxApu *m_pApu;
    LIST_ENTRY m_lstVoices; // the DSBCAPS_CTRL3D voices, by m_leDirectSound
    // the library's own buffers. they loop silence into each of the title's
    // DSMIXBIN_COUNT mix bins until its last release
    LPDIRECTSOUNDBUFFER m_apSilenceBuffers[SILENCE_BUFFERS];
    void *m_pvSilence; // the SILENCE_BYTES zeros they share

    // start with a count of 2: the title's reference and the library's own
    CDirectSound();
    ~CDirectSound();
    ULONG __stdcall AddRef();
    // a buffer may hold the last title reference. on final release, stop the
    // silence buffers, wait for them and drop the library reference
    ULONG __stdcall Release();
    HRESULT __stdcall GetSpeakerConfig(DWORD *pdwSpeakerConfig);
    HRESULT __stdcall DownloadEffectsImage(const void *pvImageBuffer,
                                           DWORD dwImageSize,
                                           const DSEFFECTIMAGELOC *pImageLoc,
                                           DSEFFECTIMAGEDESC **ppImageDesc);
    HRESULT __stdcall SetMixBinHeadroom(DWORD dwMixBin, DWORD dwHeadroom);
    HRESULT __stdcall CommitDeferredSettings();
    // run the voices' EVENT_WORK events. only Release calls it, while it waits
    // for the silence buffers to stop
    void __stdcall DoWork();
    HRESULT __stdcall CreateSoundBuffer(const DSBUFFERDESC *pdsbd,
                                        LPDIRECTSOUNDBUFFER *ppBuffer,
                                        LPUNKNOWN pUnkOuter);
    HRESULT __stdcall SetPosition(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetVelocity(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetI3DL2Listener(const DSI3DL2LISTENER *pds3dl,
                                       DWORD dwApply);
    // create the settings and APU and start the silence buffers. the caller
    // must hold the library lock. return E_OUTOFMEMORY or the APU or buffer
    // error on failure. each existing silence buffer still holds a reference to
    // this CDirectSound. if the last buffer fails during initialization,
    // Release reads through a null pointer
    HRESULT __stdcall Initialize();
};

// what a buffer is besides its data. it holds references on its CDirectSound,
// its voice in the hardware and its settings. its methods don't take the lock:
// CDirectSoundBuffer's take it, and call these. those from SetMaxDistance on
// need DSBCAPS_CTRL3D, unchecked
class CDirectSoundVoice : public CRefCount
{
  public:
    CDirectSound *m_pDirectSound;
    CMcpxVoice *m_pVoice;
    CDirectSoundVoiceSettings *m_pSettings;
    // on CDirectSound::m_lstVoices for DSBCAPS_CTRL3D, else on no list
    LIST_ENTRY m_leDirectSound;

    CDirectSoundVoice(CDirectSound *pDirectSound);
    ~CDirectSoundVoice();
    // store the voice and settings. for a DSBCAPS_CTRL3D voice, speaker
    // configuration determines OUTPUT_REAR and the DSBCAPS_ flags determine
    // OUTPUT_MUTE_AT_MAX
    void __stdcall InitializeVoice(CMcpxVoice *pVoice,
                                   CDirectSoundVoiceSettings *pSettings);
    HRESULT __stdcall SetFrequency(DWORD dwFrequency);
    // in 4096ths of an octave, as XAudioCalculatePitch gives it
    HRESULT __stdcall SetPitch(LONG lPitch);
    HRESULT __stdcall SetVolume(LONG lVolume);
    HRESULT __stdcall SetFilter(const DSFILTERDESC *pFilterDesc);
    HRESULT __stdcall SetHeadroom(DWORD dwHeadroom);
    HRESULT __stdcall SetMixBins(const DSMIXBINS *pMixBins);
    HRESULT __stdcall SetMixBinVolumes(const DSMIXBINS *pMixBins);
    HRESULT __stdcall SetMaxDistance(FLOAT flMaxDistance, DWORD dwApply);
    HRESULT __stdcall SetMinDistance(FLOAT flMinDistance, DWORD dwApply);
    HRESULT __stdcall SetPosition(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetVelocity(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetDistanceFactor(FLOAT flDistanceFactor, DWORD dwApply);
    HRESULT __stdcall SetRolloffFactor(FLOAT flRolloffFactor, DWORD dwApply);
    // apply what DS3D_DEFERRED held back. a voice that isn't playing takes it
    // when it next starts. it returns DS_OK
    HRESULT __stdcall CommitDeferredSettings();
};

// the object behind an IDirectSoundBuffer. the title's pointer is to its second
// base, not to its start
class CDirectSoundBuffer : public CDirectSoundVoice, public IDirectSoundBuffer
{
  public:
    CDirectSoundBufferSettings *m_pBufferSettings;
    CMcpxBuffer *m_pBuffer;

    CDirectSoundBuffer(CDirectSound *pDirectSound);
    ~CDirectSoundBuffer();
    ULONG __stdcall AddRef();
    ULONG __stdcall Release();
    HRESULT __stdcall Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags);
    HRESULT __stdcall Stop();
    HRESULT __stdcall StopEx(REFERENCE_TIME rtTimeStamp, DWORD dwFlags);
    HRESULT __stdcall GetStatus(DWORD *pdwStatus);
    HRESULT __stdcall SetLoopRegion(DWORD dwLoopStart, DWORD dwLoopLength);
    HRESULT __stdcall GetCurrentPosition(DWORD *pdwPlayCursor,
                                         DWORD *pdwWriteCursor);
    HRESULT __stdcall Lock(DWORD dwOffset, DWORD dwBytes, void **ppvAudioPtr1,
                           DWORD *pdwAudioBytes1, void **ppvAudioPtr2,
                           DWORD *pdwAudioBytes2, DWORD dwFlags);
    HRESULT __stdcall SetCurrentPosition(DWORD dwPlayCursor);
    HRESULT __stdcall SetVolume(LONG lVolume);
    HRESULT __stdcall SetFilter(const DSFILTERDESC *pFilterDesc);
    HRESULT __stdcall SetHeadroom(DWORD dwHeadroom);
    HRESULT __stdcall SetMixBinVolumes(const DSMIXBINS *pMixBins);
    HRESULT __stdcall SetFrequency(DWORD dwFrequency);
    HRESULT __stdcall SetMixBins(const DSMIXBINS *pMixBins);
    HRESULT __stdcall SetMaxDistance(FLOAT flMaxDistance, DWORD dwApply);
    HRESULT __stdcall SetMinDistance(FLOAT flMinDistance, DWORD dwApply);
    HRESULT __stdcall SetPosition(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetVelocity(FLOAT x, FLOAT y, FLOAT z, DWORD dwApply);
    HRESULT __stdcall SetDistanceFactor(FLOAT flDistanceFactor, DWORD dwApply);
    HRESULT __stdcall SetRolloffFactor(FLOAT flRolloffFactor, DWORD dwApply);
    HRESULT __stdcall SetBufferData(void *pvBufferData, DWORD dwBufferBytes);
    // make the settings and the buffer in the hardware. a failure leaves what
    // it made for the destructor
    HRESULT __stdcall Initialize(const DSBUFFERDESC *pdsbd);
};

#endif
