// one DirectSound voice uses one to three hardware voices. each hardware voice
// plays one or two channels
#ifndef DSOUND_VOICE_H
#define DSOUND_VOICE_H
#include <dsound.h>
#include <windef.h>
#include <winnt.h>

#include "dsound/core.h"
#include "dsound/ref_count.h"
#include "dsound/settings.h"

class CMcpxApu;

// change a voice's flags in one instruction. the APU's interrupt and its DPCs
// change them too, and can't run between its read and its write
void __fastcall dsound_word_and(volatile WORD *pwFlags, WORD wMask);
void __fastcall dsound_word_or(volatile WORD *pwFlags, WORD wMask);

// a flag that the hardware can signal
struct McpxNotification {
    BYTE unk_0[15];
    BYTE bStatus; // NOTIFICATION_RESET until it is signaled
};
#define NOTIFICATION_SIGNALED 0x1
#define NOTIFICATION_RESET 0x80 // the library writes it

// MCPX_BLOCK_NOTIFICATIONS holds a run of VOICE_NOTIFICATIONS for each hardware
// voice, from VOICE_FIRST_NOTIFICATION on. the ones before belong to no voice,
// and CMcpxCore::HoldVoiceProcessor uses the first
#define VOICE_NOTIFICATIONS 4
#define VOICE_FIRST_NOTIFICATION 2
// the one in a voice's run that says the voice ended without a Stop. LeaveList
// signals it, not the hardware
#define VOICE_NOTIFY_ENDED 3

// a voice's event, on which it calls CheckStop. a kind of voice numbers its own
// events after it
#define VOICE_EVENT_CHECK_STOP 0

// a run of notifications, or none
class CMcpxNotifier
{
  public:
    McpxNotification *m_paNotifications; // or null
    DWORD m_dwCount;

    CMcpxNotifier()
    {
        Clear();
    }
    void Clear()
    {
        m_paNotifications = 0;
        m_dwCount = 0;
    }
    // take the dwCount notifications from dwFirst on, or hardware voice
    // wVoice's run, and Reset them
    void SetNotifications(DWORD dwFirst, DWORD dwCount);
    void SetVoice(WORD wVoice);
    BOOL IsSignaled(DWORD dwIndex);
    void Reset(); // make them all NOTIFICATION_RESET
};

// a hardware voice, as the voice processor keeps it
struct McpxHardwareVoice {
    DWORD dwMixBins;
    DWORD dwFormat; // MCPX_FORMAT_ bits
    DWORD unk_8[19];
    DWORD dwState;
    DWORD dwPosition; // the sample it plays, in the low 24 bits
    DWORD unk_5c[8];
    // the low word is the number of the next hardware voice on the list. it is
    // MCPX_NO_VOICE for the last, and the voice's own number for one on no
    // list. the high word is the pitch
    DWORD dwPitchLink;
};
// in dwState, from a start until the hardware runs the voice
#define MCPX_HW_VOICE_NEW 0x100000

// the hardware voices, by number
#define MCPX_VOICES                                                            \
    ((volatile McpxHardwareVoice *)apu_memory[MCPX_BLOCK_VOICES].pvBase)

// voice processor method offsets for MCPX_VP_REG
#define PIO_SET_ANTECEDENT_VOICE 0x120
#define PIO_VOICE_ON 0x124
#define PIO_VOICE_OFF 0x128
#define PIO_VOICE_RELEASE 0x12c
#define PIO_VOICE_PAUSE 0x140
// the slot that PIO_SET_HRIR to PIO_SET_HRIR_X fill, with a pair of
// head-related impulse responses, HRIRs
#define PIO_SET_CURRENT_HRTF_ENTRY 0x160
#define PIO_SET_CURRENT_VOICE 0x2f8
#define PIO_VOICE_LOCK 0x2fc
#define PIO_SET_VOICE_CFG_VBIN 0x300 // the first six mix bins
#define PIO_SET_VOICE_CFG_FMT 0x304
#define PIO_SET_VOICE_CFG_ENV0 0x308
#define PIO_SET_VOICE_CFG_ENVA 0x30c
#define PIO_SET_VOICE_CFG_ENV1 0x310
#define PIO_SET_VOICE_CFG_ENVF 0x314
#define PIO_SET_VOICE_CFG_MISC 0x318
#define PIO_SET_VOICE_TAR_HRTF 0x31c
#define PIO_SET_VOICE_TAR_VOLA 0x360
#define PIO_SET_VOICE_TAR_VOLB 0x364
#define PIO_SET_VOICE_TAR_VOLC 0x368
#define PIO_SET_VOICE_LFO_ENV 0x36c
#define PIO_SET_VOICE_TAR_FCA 0x374
#define PIO_SET_VOICE_TAR_FCB 0x378
#define PIO_SET_VOICE_TAR_PITCH 0x37c
#define PIO_SET_VOICE_CFG_BUF_BASE 0x3a0
#define PIO_SET_VOICE_CFG_BUF_LBO 0x3a4 // the loop's first sample
#define PIO_SET_VOICE_BUF_CBO 0x3d8 // the sample it plays
#define PIO_SET_VOICE_CFG_BUF_EBO 0x3dc // the last sample it plays
// the first of 15 methods for the pair's taps, two of each HRIR in a word
#define PIO_SET_HRIR 0x400
// the last tap of each, and from bit 25 the pair's delay
#define PIO_SET_HRIR_X 0x43c

#define VOICE_HW_VOICES 3 // the most a voice holds, for six channels

// the attenuation that silences a mix bin, in 64ths of a decibel
#define MCPX_ATTENUATION_MAX 0xfff

// the three volume registers' words for each of a voice's hardware voices
struct VoiceVolumes {
    DWORD adwVolumeA[VOICE_HW_VOICES];
    DWORD adwVolumeB[VOICE_HW_VOICES];
    DWORD adwVolumeC[VOICE_HW_VOICES];
};

// m_wFlags. nothing sets MCPX_VOICE_PERSIST or an MCPX_VOICE_UNK_ bit
#define MCPX_VOICE_ALLOCATED 0x1 // holds its hardware voices
#define MCPX_VOICE_PLAYING 0x2 // from Start to Stop
#define MCPX_VOICE_PAUSED 0x4
#define MCPX_VOICE_RELEASED 0x8 // its envelopes have gone to their release
#define MCPX_VOICE_PERSIST 0x10 // gets MCPX_FORMAT_PERSIST from Start
// paused for DSBPLAY_SYNCHPLAYBACK, and counted against MCPX_SYNCH_VOICES
#define MCPX_VOICE_SYNCH_PAUSED 0x40
#define MCPX_VOICE_MAPPED 0x100 // its data is mapped
#define MCPX_VOICE_LOOPING 0x200
#define MCPX_VOICE_UNK_400 0x400
#define MCPX_VOICE_UNK_1000 0x1000
#define MCPX_VOICE_UNK_2000 0x2000
#define MCPX_VOICE_STOPPING 0x8000 // from Stop to LeaveList
// a voice with any of these is paused
#define MCPX_VOICE_PAUSES                                                      \
    (MCPX_VOICE_PAUSED | MCPX_VOICE_SYNCH_PAUSED | MCPX_VOICE_UNK_400)
// a voice is playing while it has both MCPX_VOICE_PLAYING_BITS, and stopping
// while it has both MCPX_VOICE_STOPPING_BITS
#define MCPX_VOICE_PLAYING_BITS (MCPX_VOICE_ALLOCATED | MCPX_VOICE_PLAYING)
#define MCPX_VOICE_STOPPING_BITS (MCPX_VOICE_ALLOCATED | MCPX_VOICE_STOPPING)
// flags preserved by Stop on a playing voice. CMcpxBuffer::FreeBuffer clears
// all other flags on any buffer
#define MCPX_VOICE_KEPT_BY_STOP                                                \
    (MCPX_VOICE_ALLOCATED | MCPX_VOICE_PERSIST | MCPX_VOICE_MAPPED |           \
     MCPX_VOICE_UNK_1000 | MCPX_VOICE_UNK_2000)

// bits of the format word
#define MCPX_FORMAT_LINKED 0x400000 // on all but a voice's first
// the voice stays on its list when the hardware voice ends
#define MCPX_FORMAT_PERSIST 0x800000
#define MCPX_FORMAT_LOOP 0x2000000

#define ADPCM_BLOCK_SAMPLES 64 // of each channel in an Xbox ADPCM block

// a voice in the hardware, whose one kind is CMcpxBuffer. what a call commits
// reaches its hardware voices at once. a voice that has none yet sends it all
// when it takes them
class CMcpxVoice : public CRefCount
{
  public:
    CMcpxApu *m_pApu; // a reference
    // its hardware voices, in the order of its channels, or MCPX_NO_VOICE
    WORD m_awVoices[VOICE_HW_VOICES];
    volatile WORD m_wFlags;
    // the words of its hardware voices' registers. those from m_dwEnvelope0 to
    // unk_34 are always 0
    DWORD m_dwFormat; // MCPX_FORMAT_ bits, and its last two mix bins
    DWORD m_dwMisc; // the filter's mode and its Q
    DWORD m_dwEnvelope0;
    DWORD m_dwEnvelopeA;
    DWORD m_dwEnvelope1;
    DWORD m_dwEnvelopeF;
    DWORD unk_2c; // for the method 0x350
    DWORD m_dwLfoEnvelope;
    DWORD unk_34; // for the method 0x370
    // four filter coefficients, two per word with the first in the low half.
    // VOICE_APPLY_RESULTS replaces the last two coefficients with the two
    // Results3d filters
    DWORD m_dwFilterA;
    DWORD m_dwFilterB;
    DWORD m_dwVoiceOn; // the high word of PIO_VOICE_ON's, always 0
    // the voices it mixes, linked through m_leSource. nothing adds one
    LIST_ENTRY m_lstSources;
    LIST_ENTRY m_leApu; // on CMcpxApu::m_alstVoices[m_bList]
    LIST_ENTRY m_leWork; // on CMcpxApu::m_lstWork
    LIST_ENTRY m_leSource;
    // the hardware voices it holds, or will: one for each two channels, or one
    // for DSBCAPS_MIXIN
    BYTE m_bVoiceCount;
    BYTE m_bList; // an MCPX_LIST_, or MCPX_LIST_NONE
    BYTE m_bNextHrir; // the HRIR slot that CommitHrtf fills next, 0 or 1
    CMcpxNotifier m_Notifier; // its first hardware voice's run, or none
    CDirectSoundVoiceSettings *m_pSettings; // a reference
    LARGE_INTEGER m_liStopped; // the system time Stop last stopped it at

    CMcpxVoice(CMcpxApu *pApu, CDirectSoundVoiceSettings *pSettings);
    virtual ~CMcpxVoice();
    // set the voice up by its settings' flags and format. it fails as
    // CommitFormat does. fStream is always FALSE
    virtual HRESULT InitializeVoice(BOOL fStream);
    // apply the format from settings. the channel count must be one to six
    // (unchecked). if hardware voices are already allocated and the new format
    // needs a different count, return DSERR_INVALIDCALL without changing
    // anything
    virtual HRESULT CommitFormat();
    // CMcpxApu::ServiceVoices and ForceStop call this to stop a voice that
    // ended on its own. returns TRUE if the voice had ended
    virtual BOOL ServiceVoice() = 0;
    // post an event for OnEvent to handle at rtTime, which reads as McpxEvent's
    // liTime. for a time of 0 or already past, it returns FALSE and posts
    // nothing. an EVENT_WORK event ignores rtTime, and waits for
    // CMcpxApu::ServiceWork
    virtual BOOL ScheduleEvent(DWORD dwEvent, REFERENCE_TIME rtTime,
                               DWORD dwParam) = 0;
    virtual void CancelScheduledEvent(DWORD dwEvent) = 0;
    virtual void OnEvent(DWORD dwEvent, DWORD dwParam) = 0;

    // if no hardware voices are allocated, request them and commit all
    // settings. return any error from CMcpxApu::AllocateVoices
    HRESULT AllocateHardwareVoices();
    // for a voice that has hardware voices, give them back, and clear every
    // flag but MCPX_VOICE_PERSIST. the voice must have stopped, and its data
    // must be unmapped, both unchecked
    void FreeHardwareVoices();

    // start a voice that isn't playing. it must hold its hardware voices. a
    // stop under way is waited for first. a paused voice starts paused
    void Start();
    // stop the voice, and clear its MCPX_VOICE_SYNCH_PAUSED as SetPause does.
    // it is MCPX_VOICE_STOPPING until the hardware has stopped. with fWait, the
    // call waits for that
    void Stop(BOOL fWait);
    // wait for a stop, which ForceStop ends half a second after Stop
    void WaitForStop();
    // ForceStop a voice that has taken half a second to stop. for one no longer
    // stopping, cancel VOICE_EVENT_CHECK_STOP
    void CheckStop();
    void ForceStop(); // end a stop now, and give the voice its turn
    // set the voice's MCPX_VOICE_PAUSES bits to those of dwFlags, and pause or
    // resume a playing voice to match. setting MCPX_VOICE_SYNCH_PAUSED reserves
    // its hardware voices, and clearing it unreserves them. the call fails as
    // CMcpxApu::ReserveVoices does, but sets the bits all the same. clearing
    // them then unreserves voices that were never reserved
    HRESULT SetPause(DWORD dwFlags);
    // send a playing voice's envelopes to their release
    void ReleaseEnvelopes();
    // return the current playback byte offset or zero before the hardware runs
    // the voice
    DWORD GetPosition();

    // commit the settings' mix bins and volumes, their volumes alone, or their
    // pitch. for a VOICE_MIXES voice, CommitPitch instead commits the pitch of
    // each voice it mixes. all three return DS_OK
    HRESULT CommitMixBins();
    HRESULT CommitVolume();
    HRESULT CommitPitch();
    // take a filter, or for null keep the voice's own, and commit it. a
    // VOICE_3D voice can't bypass its filter, and gets DSFILTER_MODE_MULTI. it
    // returns DS_OK
    HRESULT CommitFilter(const DSFILTERDESC *pFilterDesc);
    // play the HRIRs for pResults' angles, or default ones for a source in
    // DS3DMODE_DISABLE or a voice without angles. a null p3d or pResults means
    // the voice's own. the voice must hold its hardware voices, and angles need
    // DirectSoundUseFullHRTF first, both unchecked
    void CommitHrtf(Voice3d *p3d, Results3d *pResults);
    // work out a playing voice's Results3d again, and commit what changed. the
    // voice must be DSBCAPS_CTRL3D, and DirectSoundUseFullHRTF must come first,
    // both unchecked. the call clears the dwFlags in the voice's Voice3d, but
    // not the listeners' dwFlags
    void Commit3dSettings();
    // commit what the dwFlags of the voice's Results3d say, and clear them. the
    // voice must have a Results3d, unchecked
    void Commit3dResults();
    // leave the output buffer, if there is one: stop a playing voice, and
    // commit its mix bins, volumes and pitch again. it returns DS_OK
    HRESULT Disconnect();

    // remove the voice and its hardware voices from their lists. the voice must
    // be on a list. unless already stopping, signal VOICE_NOTIFY_ENDED and
    // queue the voice for service if fQueueTurn is set
    void LeaveList(BOOL fQueueTurn);
    // find the MCPX_LIST_ that Start puts the voice on, and the voice it goes
    // after there. null means the list's head
    void GetAntecedent(BYTE *pbList, CMcpxVoice **ppPrevious);

    // work out registers' words from the settings
    // fill the registers' DSMIXBIN_ASSIGNMENT_MAX mix bins: the voice's own,
    // and then others, which GetVolumes silences. *pdwMixBins takes the first
    // six. *pdwFormat takes the last two in its low ten bits, and keeps the
    // rest
    void GetMixBins(DWORD *pdwMixBins, DWORD *pdwFormat);
    // share the voice's mix bins out evenly among its hardware voices, in
    // order, and silence every other bin of each. the bins left over are silent
    // too, and so is a bin whose volumes add up to more than 0
    void GetVolumes(VoiceVolumes *pVolumes);
    // set *pdwPitch to the pitch register's word. its high half is the voice's
    // pitch plus its output buffer's, held from PITCH_MIN to PITCH_MAX. a
    // VOICE_MIXES voice gets 0
    void GetPitch(DWORD *pdwPitch);
    // return the format word of the voice's hardware voice i
    DWORD GetVoiceFormat(DWORD i)
    {
        DWORD dwFormat = m_dwFormat;
        if (i) {
            dwFormat |= MCPX_FORMAT_LINKED;
        }
        return dwFormat;
    }
    // BytesToSamples and SamplesToBytes count samples per channel, and count
    // only whole blocks of ADPCM
    //
    // @hack link: BytesToSamples has its body in the class rather than in
    // apu.cpp. CMcpxBuffer::PlayRegion compiles to different code when the body
    // is out of view
    DWORD BytesToSamples(DWORD dwBytes)
    {
        DWORD dwSamples = dwBytes / m_pSettings->m_Format.dwBlockAlign;
        if (m_pSettings->m_Format.wFormatTag == WAVE_FORMAT_XBOX_ADPCM) {
            dwSamples *= ADPCM_BLOCK_SAMPLES;
        }
        return dwSamples;
    }
    DWORD SamplesToBytes(DWORD dwSamples);
};

#endif
