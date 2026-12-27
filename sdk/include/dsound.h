// DirectSound plays buffers through the Xbox audio processing unit. volume
// ranges from DSBVOLUME_MIN to 0 in hundredths of a decibel
#ifndef DSOUND_H
#define DSOUND_H
#include <d3d8types.h>
#include <guiddef.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>

#define DS_OK 0
#define DSERR_INVALIDCALL ((HRESULT)0x88780032L)
#define DSERR_NODRIVER ((HRESULT)0x88780078L)

#define DSBVOLUME_MIN (-10000)
// in hertz
#define DSBFREQUENCY_MIN 188
#define DSBFREQUENCY_MAX 191983

// for DSBUFFERDESC.dwFlags
#define DSBCAPS_CTRL3D 0x10
#define DSBCAPS_CTRLFREQUENCY 0x20
#define DSBCAPS_CTRLVOLUME 0x80
#define DSBCAPS_MIXIN 0x2000 // a mix of the voices sent to it
#define DSBCAPS_MUTE3DATMAXDISTANCE 0x20000
// allocate hardware voices on first playback. the buffer keeps them while
// stopped and returns them on release or removal of its data
#define DSBCAPS_LOCDEFER 0x40000
#define DSBCAPS_FXIN 0x80000 // play the mix bin dwInputMixBin, not data

#define DSBPLAY_LOOPING 0x1
#define DSBPLAY_FROMSTART 0x2
#define DSBPLAY_SYNCHPLAYBACK 0x4 // start paused. nothing here resumes it

#define DSBSTOPEX_ENVELOPE 0x1
#define DSBSTOPEX_RELEASEWAVEFORM 0x2

#define DSBSTATUS_PLAYING 0x1
#define DSBSTATUS_PAUSED 0x2
#define DSBSTATUS_LOOPING 0x4

#define DSBLOCK_FROMWRITECURSOR 0x1
#define DSBLOCK_ENTIREBUFFER 0x2

// nothing here takes these
#define DSBPAUSE_RESUME 0
#define DSBPAUSE_PAUSE 1
#define DSBPAUSE_SYNCHPLAYBACK 2

// a DSBPOSITIONNOTIFY.dwOffset, signaled as the buffer stops
#define DSBPN_OFFSETSTOP 0xffffffff

// for dwApply
#define DS3D_IMMEDIATE 0x0
#define DS3D_DEFERRED 0x1 // at IDirectSound_CommitDeferredSettings

// for DS3DBUFFER.dwMode
#define DS3DMODE_NORMAL 0
// placed from the listener, along the listener's axes
#define DS3DMODE_HEADRELATIVE 1
#define DS3DMODE_DISABLE 2

// for DSFILTERDESC.dwMode
#define DSFILTER_MODE_BYPASS 0
#define DSFILTER_MODE_DLS2 1
#define DSFILTER_MODE_PARAMEQ 2
#define DSFILTER_MODE_MULTI 3

// a speaker configuration has its speakers in the low word, and flags above
#define DSSPEAKER_MONO 1
#define DSSPEAKER_SURROUND 2
#define DSSPEAKER_ENABLE_AC3 0x10000

#define DSSPEAKER_USE_DEFAULT 0xffffffff

// where a voice's sound goes
#define DSMIXBIN_FRONT_LEFT 0
#define DSMIXBIN_FRONT_RIGHT 1
#define DSMIXBIN_FRONT_CENTER 2
#define DSMIXBIN_LOW_FREQUENCY 3
#define DSMIXBIN_BACK_LEFT 4
#define DSMIXBIN_BACK_RIGHT 5
#define DSMIXBIN_XTLK_FRONT_LEFT 6
#define DSMIXBIN_XTLK_FRONT_RIGHT 7
#define DSMIXBIN_XTLK_BACK_LEFT 8
#define DSMIXBIN_XTLK_BACK_RIGHT 9
#define DSMIXBIN_I3DL2 10
#define DSMIXBIN_FXSEND_0 11
#define DSMIXBIN_FXSEND_15 26
#define DSMIXBIN_COUNT 31

// the most mix bins a voice plays into, which nothing checks
#define DSMIXBIN_ASSIGNMENT_MAX 8

#define DSFX_IMAGELOC_UNUSED 0xffffffff // the image doesn't have it

#define WAVE_FORMAT_PCM 0x0001
#define WAVE_FORMAT_XBOX_ADPCM 0x0069
#define WAVE_FORMAT_EXTENSIBLE 0xfffe

typedef __int64 REFERENCE_TIME;

#pragma pack(push, 1)
typedef struct WAVEFORMATEX {
    WORD wFormatTag;
    WORD nChannels;
#ifdef NGB_ARM64
    // embedded verbatim in the packed sound bank header
    unsigned int nSamplesPerSec;
    unsigned int nAvgBytesPerSec;
#else
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
#endif
    WORD nBlockAlign;
    WORD wBitsPerSample;
    WORD cbSize;
} WAVEFORMATEX;

typedef struct WAVEFORMATEXTENSIBLE {
    WAVEFORMATEX Format;
    WORD wValidBitsPerSample;
    DWORD dwChannelMask; // the mix bins, a bit each
    GUID SubFormat;
} WAVEFORMATEXTENSIBLE;
#pragma pack(pop)

typedef struct DSMIXBINVOLUMEPAIR {
    DWORD dwMixBin;
    LONG lVolume;
} DSMIXBINVOLUMEPAIR;

typedef struct DSMIXBINS {
    DWORD dwMixBinCount;
    const DSMIXBINVOLUMEPAIR *lpMixBinVolumePairs;
} DSMIXBINS;

typedef struct DSBUFFERDESC {
    DWORD dwSize;
    DWORD dwFlags; // DSBCAPS_ bits
    // bytes to allocate, not zeroed, or 0 for a buffer that waits for
    // IDirectSoundBuffer_SetBufferData
    DWORD dwBufferBytes;
    // needed, except with DSBCAPS_MIXIN or DSBCAPS_FXIN. PCM and Xbox ADPCM
    // play, and nothing checks for another
    const WAVEFORMATEX *lpwfxFormat;
    const DSMIXBINS *lpMixBins; // or null for the default
    // the mix bin a DSBCAPS_FXIN buffer plays, from DSMIXBIN_FXSEND_0 up
    DWORD dwInputMixBin;
} DSBUFFERDESC;

typedef struct DSBPOSITIONNOTIFY {
    DWORD dwOffset; // in bytes, or DSBPN_OFFSETSTOP
    HANDLE hEventNotify;
} DSBPOSITIONNOTIFY;

typedef struct DSFILTERDESC {
    DWORD dwMode; // a DSFILTER_MODE_ mode
    DWORD dwQCoefficient;
    DWORD adwCoefficients[4];
} DSFILTERDESC;

typedef struct DS3DLISTENER {
    DWORD dwSize;
    D3DVECTOR vPosition;
    D3DVECTOR vVelocity;
    D3DVECTOR vOrientFront;
    D3DVECTOR vOrientTop;
    FLOAT flDistanceFactor;
    FLOAT flRolloffFactor;
    FLOAT flDopplerFactor;
} DS3DLISTENER;

typedef struct DS3DBUFFER {
    DWORD dwSize;
    D3DVECTOR vPosition;
    D3DVECTOR vVelocity;
    // in degrees, from 0 to 360
    DWORD dwInsideConeAngle;
    DWORD dwOutsideConeAngle;
    D3DVECTOR vConeOrientation;
    LONG lConeOutsideVolume;
    FLOAT flMinDistance;
    FLOAT flMaxDistance;
    DWORD dwMode; // a DS3DMODE_ mode
    FLOAT flDistanceFactor;
    FLOAT flRolloffFactor;
    FLOAT flDopplerFactor;
} DS3DBUFFER;

// a room, in I3DL2's terms. levels are in hundredths of a decibel, times in
// seconds, flDiffusion and flDensity in percent, and flHFReference in hertz
typedef struct DSI3DL2LISTENER {
    LONG lRoom;
    LONG lRoomHF;
    FLOAT flRoomRolloffFactor;
    FLOAT flDecayTime;
    FLOAT flDecayHFRatio;
    LONG lReflections;
    FLOAT flReflectionsDelay;
    LONG lReverb;
    FLOAT flReverbDelay;
    FLOAT flDiffusion;
    FLOAT flDensity;
    FLOAT flHFReference;
} DSI3DL2LISTENER;

typedef struct DSI3DL2BUFFER {
    LONG lDirect;
    LONG lDirectHF;
    LONG lRoom;
    LONG lRoomHF;
    FLOAT flRoomRolloffFactor;
    LONG lObstructionHF;
    FLOAT flObstructionLFRatio;
    LONG lOcclusionHF;
    FLOAT flOcclusionLFRatio;
} DSI3DL2BUFFER;

// which of an image's effects are the reverb and the crosstalk
typedef struct DSEFFECTIMAGELOC {
    DWORD dwI3DL2ReverbIndex;
    DWORD dwCrosstalkIndex;
} DSEFFECTIMAGELOC;

// where a loaded effect lies
typedef struct DSEFFECTMAP {
    void *lpvCodeSegment;
    DWORD dwCodeSize;
    void *lpvStateSegment;
    DWORD dwStateSize;
    void *lpvYMemorySegment;
    DWORD dwYMemorySize;
    void *lpvScratchSegment;
    DWORD dwScratchSize;
} DSEFFECTMAP;

typedef struct DSEFFECTIMAGEDESC {
    DWORD dwEffectCount;
    DWORD dwTotalScratchSize;
    DSEFFECTMAP aEffectMaps[1]; // dwEffectCount of them
} DSEFFECTIMAGEDESC;

#ifdef __cplusplus
struct IDirectSound {
};
#endif
typedef struct IDirectSound *LPDIRECTSOUND;
typedef struct IDirectSoundBuffer *LPDIRECTSOUNDBUFFER;
typedef struct IUnknown *LPUNKNOWN;

#ifdef __cplusplus
extern "C" {
#endif

// return the shared IDirectSound object in *ppDirectSound with one added
// reference. the first call creates the object. a negative result leaves
// *ppDirectSound unchanged. a retry can return a partially initialized object
// with DS_OK. pguidDeviceId and pUnkOuter are ignored
HRESULT __stdcall DirectSoundCreate(LPGUID pguidDeviceId,
                                    LPDIRECTSOUND *ppDirectSound,
                                    LPUNKNOWN pUnkOuter);
// link the 3D functions in. call it before a DSBCAPS_CTRL3D buffer first takes
// its hardware voices, or that buffer calls through a null pointer
void __stdcall DirectSoundUseFullHRTF(void);
// pitch of dwFrequency relative to 48,000 Hz in 4096ths of an octave
LONG __stdcall XAudioCalculatePitch(DWORD dwFrequency);

// except for two no-ops, the methods below hold the library lock unless called
// above PASSIVE_LEVEL. after APU shutdown they return E_FAIL without changing
// state

#define DSSCL_PRIORITY 2
// do nothing, and return DS_OK
HRESULT __stdcall IDirectSound_SetCooperativeLevel(LPDIRECTSOUND pDirectSound,
                                                   void *hWnd, DWORD dwLevel);
// drop a reference, and return the count left. each of the title's buffers
// holds a reference too, so the last release may be a buffer's. that release
// waits for the library's own buffers to stop, and destroys the object
ULONG __stdcall IDirectSound_Release(LPDIRECTSOUND pDirectSound);
// set *pdwSpeakerConfig to the console's DSSPEAKER_ configuration
HRESULT __stdcall IDirectSound_GetSpeakerConfig(LPDIRECTSOUND pDirectSound,
                                                DWORD *pdwSpeakerConfig);
// load an effects image, and place the effects that pImageLoc names, or none
// for null. *ppImageDesc gets a description that the library keeps, unless
// ppImageDesc is null. a failure returns E_OUTOFMEMORY, but leaves the effects
// placed: a reverb's settings are then applied through a null pointer
HRESULT __stdcall IDirectSound_DownloadEffectsImage(
    LPDIRECTSOUND pDirectSound, const void *pvImageBuffer, DWORD dwImageSize,
    const DSEFFECTIMAGELOC *pImageLoc, DSEFFECTIMAGEDESC **ppImageDesc);
// dwHeadroom is 0 to 7 in the APU's steps, not in hundredths of a decibel
HRESULT __stdcall IDirectSound_SetMixBinHeadroom(LPDIRECTSOUND pDirectSound,
                                                 DWORD dwMixBin,
                                                 DWORD dwHeadroom);
// apply what DS3D_DEFERRED held back, for the listener and each 3D buffer that
// plays. a buffer that doesn't play misses the listener's changes, until it or
// the listener moves again
HRESULT __stdcall
IDirectSound_CommitDeferredSettings(LPDIRECTSOUND pDirectSound);
// create a buffer and give the caller a reference. failure leaves *ppBuffer
// unchanged. return E_OUTOFMEMORY for allocation failure or DSERR_INVALIDCALL
// if too few hardware voices are free
HRESULT __stdcall IDirectSound_CreateSoundBuffer(LPDIRECTSOUND pDirectSound,
                                                 const DSBUFFERDESC *pdsbd,
                                                 LPDIRECTSOUNDBUFFER *ppBuffer,
                                                 LPUNKNOWN pUnkOuter);
HRESULT __stdcall IDirectSound_SetPosition(LPDIRECTSOUND pDirectSound, FLOAT x,
                                           FLOAT y, FLOAT z, DWORD dwApply);
HRESULT __stdcall IDirectSound_SetVelocity(LPDIRECTSOUND pDirectSound, FLOAT x,
                                           FLOAT y, FLOAT z, DWORD dwApply);
// set reverb. return DSERR_INVALIDCALL until an I3DL2 reverb is installed
HRESULT __stdcall IDirectSound_SetI3DL2Listener(LPDIRECTSOUND pDirectSound,
                                                const DSI3DL2LISTENER *pds3dl,
                                                DWORD dwApply);

// do nothing, and return DS_OK
HRESULT __stdcall IDirectSoundBuffer_Unlock(LPDIRECTSOUNDBUFFER pBuffer,
                                            void *pvLock1, DWORD dwLockSize1,
                                            void *pvLock2, DWORD dwLockSize2);
ULONG __stdcall IDirectSoundBuffer_Release(LPDIRECTSOUNDBUFFER pBuffer);
// resume at the stopped position or restart with DSBPLAY_FROMSTART. a playing
// buffer continues and loops only if dwFlags includes DSBPLAY_LOOPING. wait for
// a pending stop to finish. return DSERR_INVALIDCALL if too few hardware voices
// are free or E_OUTOFMEMORY if the data cannot be mapped
HRESULT __stdcall IDirectSoundBuffer_Play(LPDIRECTSOUNDBUFFER pBuffer,
                                          DWORD dwReserved1, DWORD dwReserved2,
                                          DWORD dwFlags);
// stop now, and keep the place for the next play
HRESULT __stdcall IDirectSoundBuffer_Stop(LPDIRECTSOUNDBUFFER pBuffer);
// stop at rtTimeStamp in 100 ns units. zero stops now. a negative value
// specifies a delay from now. DSBSTOPEX_ENVELOPE releases the envelopes.
// DSBSTOPEX_RELEASEWAVEFORM ends the loop only with DSBSTOPEX_ENVELOPE
HRESULT __stdcall IDirectSoundBuffer_StopEx(LPDIRECTSOUNDBUFFER pBuffer,
                                            REFERENCE_TIME rtTimeStamp,
                                            DWORD dwFlags);
// loop dwLoopLength bytes from dwLoopStart or to the end for a zero length. a
// loop past the end returns DSERR_INVALIDCALL without changes. a playing buffer
// applies the new loop immediately
HRESULT __stdcall IDirectSoundBuffer_SetLoopRegion(LPDIRECTSOUNDBUFFER pBuffer,
                                                   DWORD dwLoopStart,
                                                   DWORD dwLoopLength);
// report DSBSTATUS_PLAYING or DSBSTATUS_PAUSED plus DSBSTATUS_LOOPING if
// applicable. a stopped buffer reports zero once the hardware releases it
HRESULT __stdcall IDirectSoundBuffer_GetStatus(LPDIRECTSOUNDBUFFER pBuffer,
                                               DWORD *pdwStatus);
// report the playback and safe write positions in bytes. either output may be
// null. a stopped buffer returns its resume position for both. the write cursor
// wraps correctly only if the loop start is a multiple of the loop length.
// asking for the write cursor during playback with no data divides by zero
HRESULT __stdcall IDirectSoundBuffer_GetCurrentPosition(
    LPDIRECTSOUNDBUFFER pBuffer, DWORD *pdwPlayCursor, DWORD *pdwWriteCursor);
// set the playback position in bytes. a stopped buffer resumes there next time.
// a position beyond the loop ends looping
HRESULT __stdcall
IDirectSoundBuffer_SetCurrentPosition(LPDIRECTSOUNDBUFFER pBuffer,
                                      DWORD dwPlayCursor);
// return pointers into the buffer for dwBytes starting at dwOffset. if the
// range wraps, the second pointer and size describe the part at the beginning.
// otherwise the second pointer is null and its size is zero. dwOffset must be
// inside the buffer
HRESULT __stdcall IDirectSoundBuffer_Lock(LPDIRECTSOUNDBUFFER pBuffer,
                                          DWORD dwOffset, DWORD dwBytes,
                                          void **ppvAudioPtr1,
                                          DWORD *pdwAudioBytes1,
                                          void **ppvAudioPtr2,
                                          DWORD *pdwAudioBytes2, DWORD dwFlags);
// use pvBufferData without taking ownership. for a null pointer, allocate
// dwBufferBytes without clearing them or drop the data if the size is zero. a
// change stops playback and resets the position to zero. failures return a
// negative value. do not lock the buffer after allocation failure
HRESULT __stdcall IDirectSoundBuffer_SetBufferData(LPDIRECTSOUNDBUFFER pBuffer,
                                                   void *pvBufferData,
                                                   DWORD dwBufferBytes);
// dwFrequency is in hertz, or 0 for the format's own
HRESULT __stdcall IDirectSoundBuffer_SetFrequency(LPDIRECTSOUNDBUFFER pBuffer,
                                                  DWORD dwFrequency);
// set the volume before subtracting the buffer headroom
HRESULT __stdcall IDirectSoundBuffer_SetVolume(LPDIRECTSOUNDBUFFER pBuffer,
                                               LONG lVolume);
// set the headroom subtracted from volume in hundredths of a decibel
HRESULT __stdcall IDirectSoundBuffer_SetHeadroom(LPDIRECTSOUNDBUFFER pBuffer,
                                                 DWORD dwHeadroom);
HRESULT __stdcall IDirectSoundBuffer_SetFilter(LPDIRECTSOUNDBUFFER pBuffer,
                                               const DSFILTERDESC *pFilterDesc);
// null gives the default: the 3D bins for a DSBCAPS_CTRL3D buffer, and
// otherwise the speakers of its channels
HRESULT __stdcall IDirectSoundBuffer_SetMixBins(LPDIRECTSOUNDBUFFER pBuffer,
                                                const DSMIXBINS *pMixBins);
// a bin the buffer doesn't play into keeps its volume for later
HRESULT __stdcall
IDirectSoundBuffer_SetMixBinVolumes(LPDIRECTSOUNDBUFFER pBuffer,
                                    const DSMIXBINS *pMixBins);

// these need a DSBCAPS_CTRL3D buffer, unchecked. a buffer that doesn't play
// takes the change at its next play
HRESULT __stdcall IDirectSoundBuffer_SetMaxDistance(LPDIRECTSOUNDBUFFER pBuffer,
                                                    FLOAT flMaxDistance,
                                                    DWORD dwApply);
HRESULT __stdcall IDirectSoundBuffer_SetMinDistance(LPDIRECTSOUNDBUFFER pBuffer,
                                                    FLOAT flMinDistance,
                                                    DWORD dwApply);
HRESULT __stdcall IDirectSoundBuffer_SetPosition(LPDIRECTSOUNDBUFFER pBuffer,
                                                 FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply);
HRESULT __stdcall IDirectSoundBuffer_SetVelocity(LPDIRECTSOUNDBUFFER pBuffer,
                                                 FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply);
HRESULT __stdcall
IDirectSoundBuffer_SetDistanceFactor(LPDIRECTSOUNDBUFFER pBuffer,
                                     FLOAT flDistanceFactor, DWORD dwApply);
HRESULT __stdcall
IDirectSoundBuffer_SetRolloffFactor(LPDIRECTSOUNDBUFFER pBuffer,
                                    FLOAT flRolloffFactor, DWORD dwApply);

#ifdef __cplusplus
}

struct IDirectSoundBuffer {
    ULONG Release()
    {
        return IDirectSoundBuffer_Release(this);
    }
    HRESULT Play(DWORD dwReserved1, DWORD dwReserved2, DWORD dwFlags)
    {
        return IDirectSoundBuffer_Play(this, dwReserved1, dwReserved2, dwFlags);
    }
    HRESULT Stop()
    {
        return IDirectSoundBuffer_Stop(this);
    }
    HRESULT GetStatus(DWORD *pdwStatus)
    {
        return IDirectSoundBuffer_GetStatus(this, pdwStatus);
    }
    HRESULT SetBufferData(void *pvBufferData, DWORD dwBufferBytes)
    {
        return IDirectSoundBuffer_SetBufferData(this, pvBufferData,
                                                dwBufferBytes);
    }
};
#endif

#endif
