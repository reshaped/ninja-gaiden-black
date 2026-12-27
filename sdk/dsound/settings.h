// library, voice and buffer settings. voices retain their settings even while
// no hardware voices are assigned
#ifndef DSOUND_SETTINGS_H
#define DSOUND_SETTINGS_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

#include "dsound/ds3d.h"
#include "dsound/ref_count.h"

class CDirectSoundBuffer;

// the speaker configuration in use, which CDirectSoundSettings' constructor
// sets. its SPEAKER_LAYOUT bits hold DSSPEAKER_MONO, DSSPEAKER_SURROUND or
// stereo, and the bits above them hold DSSPEAKER_ flags
extern DWORD speaker_config;
#define SPEAKER_LAYOUT 0xffff
// keeps 3D voices off the rear speakers. GetSpeakerConfig leaves it out
#define SPEAKER_NO_3D_REAR 0x80000000

// DSBCAPS_MIXIN input follows the last title mix bin
#define MIXBIN_SUBMIX DSMIXBIN_COUNT
#define MCPX_MIXBINS (MIXBIN_SUBMIX + 1)

// the library's own settings, which CDirectSound shares with its CMcpxApu
class CDirectSoundSettings : public CRefCount
{
  public:
    // most recent effect image locations, even if the image failed to load
    DSEFFECTIMAGELOC m_EffectLocations;
    // by mix bin, in the APU's own steps, not hundredths of a decibel. the APU
    // takes the low 3 bits
    BYTE m_abMixBinHeadroom[MCPX_MIXBINS];
    Listener3d m_3dListener;
    I3dl2Listener3d m_I3dl2Listener;

    // start with default listeners and no effects, and set speaker_config
    CDirectSoundSettings();
    // copy effect image locations from *pLocations. a null pointer marks all
    // locations DSFX_IMAGELOC_UNUSED
    void SetEffectImageLocations(const DSEFFECTIMAGELOC *pLocations);
};

// voice settings combine DSBCAPS_ flags with the bits below. a DSBUFFERDESC can
// supply the first three, though the game never does. the library sets the last
// two.
// VOICE_INPUT_MIXBIN plays the input mix bin like DSBCAPS_FXIN but accepts no
// voice output
#define VOICE_INPUT_MIXBIN 0x100000
// use the 3D hardware voices, mix bins and HRTF without a 3D source
#define VOICE_HRTF 0x200000
#define VOICE_KEEP_RESULTS 0x400000 // keep a Results3d with no 3D source
// the voice's Results3d goes into its volumes, pitch and filter
#define VOICE_APPLY_RESULTS 0x1000000
#define VOICE_BORROWED_DATA 0x80000000 // the library must not free it
// a voice with one of these plays a mix bin, not data. it has no format, pitch
// or headroom of its own, and goes on MCPX_LIST_MIX
#define VOICE_MIXES (DSBCAPS_MIXIN | DSBCAPS_FXIN | VOICE_INPUT_MIXBIN)
// these voices play the input mix bin m_dwInputMixBin
#define VOICE_PLAYS_INPUT (DSBCAPS_FXIN | VOICE_INPUT_MIXBIN)
// other voices may send it their output
#define VOICE_SUBMIX (DSBCAPS_MIXIN | DSBCAPS_FXIN)
// the voice takes 3D hardware voices
#define VOICE_3D (DSBCAPS_CTRL3D | VOICE_HRTF)

// a voice's first headroom, in hundredths of a decibel. one with a VOICE_MIXES
// or VOICE_3D bit starts with 0
#define VOICE_DEFAULT_HEADROOM 600

struct VoiceFormat {
    WORD wFormatTag; // WAVE_FORMAT_PCM or WAVE_FORMAT_XBOX_ADPCM
    BYTE bChannelCount;
    BYTE bBitsPerSample; // 4 for WAVE_FORMAT_XBOX_ADPCM
    DWORD dwSamplesPerSec;
    DWORD dwBlockAlign; // in bytes, the low byte of nBlockAlign
};

// a voice's settings, which CDirectSoundVoice sets and its CMcpxVoice reads.
// volumes and headroom are in hundredths of a decibel
class CDirectSoundVoiceSettings : public CRefCount
{
  public:
    DWORD m_dwFlags; // DSBCAPS_ and VOICE_ bits
    VoiceFormat m_Format;
    LONG m_lPitch; // in 4096ths of an octave, 0 for 48,000 hertz
    LONG m_lVolume; // the title's volume, less m_lHeadroom
    LONG m_lHeadroom;
    DWORD m_dwMixBinCount;
    BYTE m_abMixBins[DSMIXBIN_ASSIGNMENT_MAX];
    // one volume per mix bin, including bins unused by this voice
    LONG m_alMixBinVolumes[MCPX_MIXBINS];
    // the buffer the voice's output goes to, held by a reference, or null for
    // the mix bins. nothing gives a voice one
    CDirectSoundBuffer *m_pOutputBuffer;
    Voice3d *m_p3d; // for DSBCAPS_CTRL3D, else null
    // for DSBCAPS_CTRL3D or VOICE_KEEP_RESULTS, else null
    Results3d *m_p3dResults;

    ~CDirectSoundVoiceSettings();
    // take dwFlags, the format and the mix bins, and start the title's volume
    // at 0. for null pMixBins, a voice takes the bins of its format's channel
    // mask. a VOICE_3D voice, or a format without a mask, takes SetMixBinList's
    // default. it fails with E_OUTOFMEMORY, before it has taken a format or mix
    // bins
    HRESULT Initialize(DWORD dwFlags, const WAVEFORMATEX *pwfxFormat,
                       const DSMIXBINS *pMixBins);
    // take the format, and the pitch that plays it. with fDefaultMixBins it
    // also takes the mix bins of the format's channel mask, at a volume of 0,
    // but not for VOICE_3D. it returns TRUE when it took them
    BOOL SetFormat(const WAVEFORMATEX *pwfxFormat, BOOL fDefaultMixBins);
    // play into the mix bins of pMixBins at their volumes. pass at most
    // DSMIXBIN_ASSIGNMENT_MAX bins, each below MCPX_MIXBINS. the code does not
    // check these limits. null gives a VOICE_3D voice the 3D bins. null gives
    // any other voice the speakers for the channels of its format, and the
    // format must have fewer than 8 channels
    void SetMixBinList(const DSMIXBINS *pMixBins);
    // set the volumes of pMixBins' bins, but not which bins the voice plays
    // into. each bin must be below MCPX_MIXBINS, unchecked
    void SetMixBinVolumes(const DSMIXBINS *pMixBins);
    // add dwMixBin to the voice's mix bins, until it is there once for each
    // channel. a full list loses its last entries to make room
    void AddMixBin(DWORD dwMixBin);
    // send output to pOutputBuffer or, for null, to the remaining mix bins. a
    // VOICE_SUBMIX buffer replaces the current mix bin list with its input bin.
    // replacing that buffer removes the input bin without restoring the old
    // list
    void SetOutputBuffer(CDirectSoundBuffer *pOutputBuffer);
    // take dwHeadroom, and keep the title's volume
    void SetHeadroom(DWORD dwHeadroom)
    {
        LONG lDelta = m_lHeadroom - dwHeadroom;
        m_lHeadroom = dwHeadroom;
        m_lVolume += lDelta;
    }
};

// a buffer's settings, which CDirectSoundBuffer sets and its CMcpxBuffer reads.
// offsets and lengths are in bytes. nothing gives a buffer notifications
class CDirectSoundBufferSettings : public CDirectSoundVoiceSettings
{
  public:
    BYTE *m_pbBufferData; // or null
    DWORD m_dwBufferBytes;
    // the part that plays. SetBufferMemory sets it to the whole of the data
    DWORD m_dwPlayStart;
    DWORD m_dwPlayBytes;
    DWORD m_dwLoopStart; // byte offset from m_dwPlayStart
    DWORD m_dwLoopLength;
    // the mix bin a VOICE_PLAYS_INPUT buffer plays, from DSMIXBIN_FXSEND_0 up,
    // or MIXBIN_SUBMIX for DSBCAPS_MIXIN
    DWORD m_dwInputMixBin;
    DSBPOSITIONNOTIFY *m_paNotifies; // the library's, by offset, or null
    DWORD m_dwNotifyCount;

    ~CDirectSoundBufferSettings();
    // play dwPlayLength bytes from dwPlayStart, and loop all of them
    void SetPlayRegion(DWORD dwPlayStart, DWORD dwPlayLength);
    // free any previous library allocation. use dwBufferBytes at pvBufferData
    // without taking ownership. for null pvBufferData, allocate dwBufferBytes
    // without clearing them. a size of zero leaves no data. E_OUTOFMEMORY also
    // leaves no data but preserves the requested m_dwBufferBytes
    HRESULT SetBufferMemory(void *pvBufferData, DWORD dwBufferBytes);
    // replace the notification list with a sorted copy of paNotifies. on
    // E_OUTOFMEMORY the list is empty but m_dwNotifyCount retains the
    // requested count
    HRESULT SetNotificationPositions(DWORD dwNotifyCount,
                                     const DSBPOSITIONNOTIFY *paNotifies);
    // take *pdsbd and allocate its dwBufferBytes, or fail with E_OUTOFMEMORY
    HRESULT Initialize(const DSBUFFERDESC *pdsbd);
};

// copy PCM or Xbox ADPCM into *pFormat. leave it unchanged for other formats.
// return the WAVE_FORMAT_EXTENSIBLE channel mask or 0 if absent
DWORD dsound_copy_format(VoiceFormat *pFormat, const WAVEFORMATEX *pwfxFormat);

#endif
