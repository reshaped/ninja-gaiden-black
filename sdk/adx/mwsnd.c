// each MWSND port manages a DirectSound buffer

#include <dsound.h>
#include <limits.h>
#include <string.h>
#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include "adx/mwerr.h"
#include "adx/mwsnd.h"
#include "adx/rnadmy.h"
#include "adx/mwsnd/text.inc"
#include "adx/mwsnd/values.inc"

// a buffer's format
#define MAX_NCH 2
#define FORMAT_SFREQ 44100
#define FORMAT_BPS 16
// a wait for a buffer to stop or to play lasts 1/1500 of a second at most
#define STATUS_WAIT_DIVISOR 1500

#define MWSND_ABS(x) ((x) >= 0 ? (x) : -(x))

void mwSndInit(void *obj);
void mwSndFinish(void);
MwSndPort *mwSndOpenPort(int nch);
void mwSndStop(MwSndPort *port);
int mwsnd_get_buffer_samples(MwSndPort *port);
int mwsnd_get_position(MwSndPort *port);
void mwsnd_set_frequency(MwSndPort *port, int sfreq);
int mwsnd_get_frequency(MwSndPort *port);
void mwsnd_set_bits(MwSndPort *port, int bps);
int mwsnd_get_bits(MwSndPort *port);
void mwSndSetVol(MwSndPort *port, int vol);
int mwsnd_get_volume(MwSndPort *port);
int mwsnd_get_pan(MwSndPort *port, int ch);
void mwSndSetBalance(MwSndPort *port, int balance);
int mwsnd_get_balance(MwSndPort *port);
void mwsnd_write(MwSndPort *port, int ch, int pos, void *smpl, int nsmpl);
void mwsnd_rewind(MwSndPort *port);
int mwsnd_zero_result(MwSndPort *port, int arg, int *res);
void mwsnd_close_port(MwSndPort *port);
void mwSndPlay(MwSndPort *port);
void mwsnd_set_pan(MwSndPort *port, int ch, int pan);
void mwsnd_set_ex_prm(MwSndPort *port, int kind, int arg0, int arg1);
void mwsnd_set_channels(MwSndPort *port, int nch);

static LPDIRECTSOUND mwsnd_direct_sound;
static int unread_45f2a4; // mwSndInit sets it
static int mwsnd_ctrl3d; // the ctrl3d that ports open with. it is always 0

// pan distance from the channel's side indexes a cosine gain table. each step
// covers three degrees. only steps 0 through 30 are used
const float mwsnd_pan_gains[32] = {
#include "adx/mwsnd/mwsnd_pan_gains.inc"
};

// speaker attenuation in hundredths of a decibel. each pan step away from the
// speaker advances the cosine by six degrees. step 15 and beyond use
// DSBVOLUME_MIN
const int mwsnd_pan_attenuations[32] = {
#include "adx/mwsnd/mwsnd_pan_attenuations.inc"
};

// distance along one axis uses 90/254 degrees per step. at 254 steps and beyond
// the attenuation is DSBVOLUME_MIN
const int mwsnd_position_attenuations[256] = {
#include "adx/mwsnd/mwsnd_position_attenuations.inc"
};

// laid out as a MwRnaSndInterface
void *mwsnd_interface[sizeof(MwRnaSndInterface) / sizeof(void *)] = {
#include "adx/mwsnd/mwsnd_interface.inc"
};

// laid out as a MwRnaSndFunctions
void *mwsnd_port_functions[sizeof(MwRnaSndFunctions) / sizeof(void *)] = {
    0,
    0,
    0,
    mwsnd_close_port,
    mwSndPlay,
    mwSndStop,
    mwsnd_get_buffer_samples,
    mwsnd_set_channels,
    mwsnd_get_position,
    mwsnd_set_frequency,
    mwsnd_get_frequency,
    mwsnd_set_bits,
    mwsnd_get_bits,
    mwSndSetVol,
    mwsnd_get_volume,
    mwsnd_set_pan,
    mwsnd_get_pan,
    mwSndSetBalance,
    mwsnd_get_balance,
    mwsnd_set_ex_prm,
    rnadmy_get_ex_prm,
    mwsnd_write,
    mwsnd_rewind,
    rnadmy_get_trns_stat,
    mwsnd_zero_result,
    rnadmy_nothing,
};

// the bytes of a buffer for each of its channels
int mwsnd_chan_bufsize = MWSND_CHAN_BUFSIZE_INITIAL;

// cleared by the first mwsnd_enter and the last mwsnd_leave
int unread_45ed10 = 0;

// @hack type: volatile int, not plain int
volatile int mwsnd_enter_cnt = 0;

MwSndPort mwsnd_ports[MWSND_PORT_MAX] = {0};

void mwsnd_enter(void)
{
    if (++mwsnd_enter_cnt == 1) {
        unread_45ed10 = 0;
    }
}

void mwsnd_leave(void)
{
    if (--mwsnd_enter_cnt == 0) {
        unread_45ed10 = 0;
    }
}

void mwsnd_set_format(int nch, WAVEFORMATEX *format)
{
    memset(format, 0, sizeof(*format));
    format->wFormatTag = WAVE_FORMAT_PCM;
    format->nChannels = nch;
    format->nSamplesPerSec = FORMAT_SFREQ;
    format->wBitsPerSample = FORMAT_BPS;
    format->nBlockAlign = nch * (FORMAT_BPS / CHAR_BIT);
    // @hack redundant: the store to cbSize, which the memset has cleared
    format->cbSize = 0;
    format->nAvgBytesPerSec = format->nBlockAlign * FORMAT_SFREQ;
}

void mwsnd_stop_buffer(LPDIRECTSOUNDBUFFER buffer)
{
    DWORD status;
    LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    LARGE_INTEGER start;
    if (IDirectSoundBuffer_Stop(buffer) != DS_OK) {
        mwRnaErrCallFunc(STOP_FAILED_TEXT);
        return;
    }
    QueryPerformanceCounter(&start);
    IDirectSoundBuffer_GetStatus(buffer, &status);
    while (status & DSBSTATUS_PLAYING) {
        QueryPerformanceFrequency(&frequency);
        frequency.QuadPart /= STATUS_WAIT_DIVISOR;
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart > frequency.QuadPart ||
            now.QuadPart <= start.QuadPart) {
            break;
        }
        IDirectSoundBuffer_GetStatus(buffer, &status);
    }
}

void mwSndInit(void *obj)
{
    int i;
    mwsnd_direct_sound = obj;
    unread_45f2a4 = 0x700;
    for (i = 0; i < MWSND_PORT_MAX; i++) {
        mwsnd_ports[i].used = 0;
        mwsnd_ports[i].buffer = 0;
    }
}

void mwSndFinish(void)
{
    int i;
    mwsnd_direct_sound = 0;
    for (i = 0; i < MWSND_PORT_MAX; i++) {
        mwsnd_ports[i].used = 0;
        mwsnd_ports[i].buffer = 0;
    }
    mwsnd_ctrl3d = 0;
    mwsnd_chan_bufsize = MWSND_CHAN_BUFSIZE_INITIAL;
}

MwSndPort *mwsnd_alloc_port(void)
{
    MwSndPort *port = 0;
    int i;
    for (i = 0; i < MWSND_PORT_MAX; i++) {
        if (mwsnd_ports[i].used == 0) {
            port = &mwsnd_ports[i];
            break;
        }
    }
    return port;
}

LPDIRECTSOUNDBUFFER mwsnd_create_buffer(int nch, int size)
{
    LPDIRECTSOUNDBUFFER buffer = 0;
    WAVEFORMATEX format;
    DSBUFFERDESC desc;
    if (mwsnd_direct_sound == 0) {
        mwRnaErrCallFunc(NO_DIRECT_SOUND_TEXT);
        return 0;
    }
    memset(&desc, 0, sizeof(desc));
    memset(&format, 0, sizeof(format));
    format.cbSize = 0;
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = nch;
    format.nSamplesPerSec = FORMAT_SFREQ;
    format.nBlockAlign = nch * (FORMAT_BPS / CHAR_BIT);
    format.wBitsPerSample = FORMAT_BPS;
    format.nAvgBytesPerSec = format.nBlockAlign * FORMAT_SFREQ;
    desc.dwSize = sizeof(desc);
    desc.dwFlags =
        DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME | DSBCAPS_LOCDEFER;
    desc.lpwfxFormat = &format;
    desc.dwBufferBytes = size;
    if (mwsnd_ctrl3d == 1 && nch == 1) {
        desc.dwFlags |= DSBCAPS_CTRL3D;
    }
    if (FAILED(IDirectSound_CreateSoundBuffer(mwsnd_direct_sound, &desc,
                                              &buffer, 0)) ||
        buffer == 0) {
        mwRnaErrCallFunc(CREATE_BUFFER_FAILED_TEXT);
        // @hack redundant: the store to buffer, which is null already
        buffer = 0;
    }
    // @bug memory: a buffer that wasn't made gets its headroom all the same,
    // through the null pointer
    IDirectSoundBuffer_SetHeadroom(buffer, 0);
    return buffer;
}

MwSndPort *mwSndOpenPort(int nch)
{
    MwSndPort *port;
    LPDIRECTSOUNDBUFFER buffer;
    WAVEFORMATEX format;
    if (nch < 1 || nch > MAX_NCH) {
        mwRnaErrCallFunc(OPEN_PORT_NCH_TEXT);
        return 0;
    }
    port = mwsnd_alloc_port();
    if (port == 0) {
        mwRnaErrCallFunc(OPEN_PORT_NO_PORT_TEXT);
        return 0;
    }
    memset(port, 0, sizeof(*port));
    port->snd.vtbl = (const MwRnaSndFunctions *)mwsnd_port_functions;
    buffer = mwsnd_create_buffer(nch, mwsnd_chan_bufsize * nch);
    if (buffer == 0) {
        memset(port, 0, sizeof(*port));
        // @hack redundant: the store to used, which the memset has cleared
        port->used = 0;
        return 0;
    }
    port->buffer = buffer;
    port->ctrl3d = mwsnd_ctrl3d;
    mwsnd_set_format(nch, &format);
    port->format = format;
    port->in_nch = nch;
    port->nch = nch;
    port->unk_50 = 0;
    port->unk_54 = -127;
    // @hack redundant: test nch == 2 in the second branch instead of using else
    if (nch == 1) {
        port->pan[0] = MWRNA_PAN_CENTER;
        port->pan[1] = MWRNA_PAN_CENTER;
    } else if (nch == 2) {
        port->pan[0] = MWRNA_PAN_LEFT;
        port->pan[1] = MWRNA_PAN_RIGHT;
    }
    port->used = 1;
    return port;
}

void mwSndStop(MwSndPort *port)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    mwsnd_stop_buffer(port->buffer);
}

// bytes to lock when probing for the buffer's base address
#define PROBE_BYTES 8

// it also sets the port's data. it returns 0 after a failed Lock
int mwsnd_get_buffer_samples(MwSndPort *port)
{
    void *data_1;
    DWORD bytes_1;
    void *data_2;
    DWORD bytes_2;
    if (IDirectSoundBuffer_Lock(port->buffer, 0, PROBE_BYTES, &data_1, &bytes_1,
                                &data_2, &bytes_2, 0) != DS_OK) {
        mwRnaErrCallFunc(LOCK_FAILED_TEXT);
        return 0;
    }
    IDirectSoundBuffer_Unlock(port->buffer, data_1, bytes_1, data_2, bytes_2);
    port->data = data_1;
    return mwsnd_chan_bufsize / port->format.wBitsPerSample * CHAR_BIT;
}

int mwsnd_get_position(MwSndPort *port)
{
    DWORD play;
    DWORD write;
    // @hack redundant: the rewind branch sets position to zero a second time
    int position = 0;
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    if (port->rewind == 1) {
        position = 0;
    } else if (IDirectSoundBuffer_GetCurrentPosition(port->buffer, &play,
                                                     &write) == DS_OK) {
        position = play / (port->format.wBitsPerSample / CHAR_BIT) / port->nch;
    }
    return position;
}

void mwsnd_set_frequency(MwSndPort *port, int sfreq)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    if (sfreq > DSBFREQUENCY_MAX) {
        sfreq = DSBFREQUENCY_MAX;
    } else if (sfreq < DSBFREQUENCY_MIN) {
        sfreq = DSBFREQUENCY_MIN;
    }
    port->format.nSamplesPerSec = sfreq;
}

int mwsnd_get_frequency(MwSndPort *port)
{
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    return port->format.nSamplesPerSec;
}

void mwsnd_set_bits(MwSndPort *port, int bps)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    port->format.wBitsPerSample = bps;
}

int mwsnd_get_bits(MwSndPort *port)
{
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    return port->format.wBitsPerSample;
}

// vol is in tenths of a decibel, and DirectSound's volumes in hundredths
void mwSndSetVol(MwSndPort *port, int vol)
{
    int attenuation;
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    port->attenuation = vol * 10;
    if (port->attenuation > 0) {
        port->attenuation = 0;
    } else if (port->attenuation < DSBVOLUME_MIN) {
        port->attenuation = DSBVOLUME_MIN;
    }
    attenuation = port->attenuation_offset + port->attenuation;
    if (attenuation > 0) {
        attenuation = 0;
    } else if (attenuation < DSBVOLUME_MIN) {
        attenuation = DSBVOLUME_MIN;
    }
    if (IDirectSoundBuffer_SetVolume(port->buffer, attenuation) != DS_OK) {
        mwRnaErrCallFunc(SET_VOLUME_FAILED_TEXT);
    }
}

// it returns 0, whatever the volume
int mwsnd_get_volume(MwSndPort *port)
{
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    return 0;
}

// it returns 0, whatever the pan
int mwsnd_get_pan(MwSndPort *port, int ch)
{
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    return 0;
}

// save the pan setting for subsequent writes
void mwsnd_keep_pan(MwSndPort *port, int ch, int pan)
{
    if (ch == 0) {
        port->pan[0] = pan;
    } else if (ch == 1) {
        port->pan[1] = pan;
    }
    port->attenuation_offset = 0;
}

void mwSndSetBalance(MwSndPort *port, int balance)
{
    if (port->ctrl3d == 1) {
        return;
    }
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    if (balance < MWRNA_PAN_LEFT) {
        balance = MWRNA_PAN_LEFT;
    } else if (balance > MWRNA_PAN_RIGHT) {
        balance = MWRNA_PAN_RIGHT;
    }
    port->balance = balance;
    // @bug logic: this stores the balance but always reports a SetPan failure
    // without applying it to the buffer. no caller sets a balance
    mwRnaErrCallFunc(SET_PAN_FAILED_TEXT);
}

int mwsnd_get_balance(MwSndPort *port)
{
    if (port->used == 0) {
        return 0;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return 0;
    }
    return port->balance;
}

// set the rate as mwsnd_set_frequency does, and give it to the buffer now
// instead of at the next play
void mwsnd_change_frequency(MwSndPort *port, int sfreq)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    mwsnd_set_frequency(port, sfreq);
    if (IDirectSoundBuffer_SetFrequency(port->buffer,
                                        mwsnd_get_frequency(port)) != DS_OK) {
        mwRnaErrCallFunc(SET_FREQUENCY_FAILED_TEXT);
    }
}

#define CENTER_GAIN 0.70710677F // 3 decibels down

// the copies below take 16-bit samples of one channel at from. to holds two
// channels, a sample of each in turn, and bytes counts both

// to both channels alike
void mwsnd_copy_centred(void *to, void *from, int bytes)
{
    short *out = (short *)to;
    short *mono = (short *)from;
    int pairs = bytes / 2 / sizeof(short);
    int i;
    for (i = 0; i < pairs; i++) {
        *out++ = (short)(*mono * CENTER_GAIN);
        *out++ = (short)(*mono * CENTER_GAIN);
        mono++;
    }
}

// to one channel, whose first sample is at to. the other is left alone
void mwsnd_copy_to_channel(void *to, void *from, int bytes)
{
    short *out = (short *)to;
    short *mono = (short *)from;
    int pairs = bytes / 2 / sizeof(short);
    int i;
    for (i = 0; i < pairs; i++) {
        *out = *mono++;
        out += 2;
    }
}

// to both channels, by the pan of channel 0
void mwsnd_copy_panned(MwSndPort *port, void *to, void *from, int bytes)
{
    short *out = (short *)to;
    short *mono = (short *)from;
    float left = mwsnd_pan_gains[MWSND_ABS(port->pan[0] - MWRNA_PAN_LEFT)];
    float right = mwsnd_pan_gains[MWSND_ABS(port->pan[0] - MWRNA_PAN_RIGHT)];
    int pairs = bytes / 2 / sizeof(short);
    int i;
    for (i = 0; i < pairs; i++) {
        *out++ = (short)(*mono * left);
        *out++ = (short)(*mono * right);
        mono++;
    }
}

// onto what both channels hold, by the pan of channel 1. each sum is held
// within a short
void mwsnd_mix_panned(MwSndPort *port, void *to, void *from, int bytes)
{
    short *out = (short *)to;
    short *mono = (short *)from;
    short *held = (short *)to;
    float left = mwsnd_pan_gains[MWSND_ABS(port->pan[1] - MWRNA_PAN_LEFT)];
    float right = mwsnd_pan_gains[MWSND_ABS(port->pan[1] - MWRNA_PAN_RIGHT)];
    // @hack spelling: keep float sums and cast at each use instead of
    // using int sums
    float l;
    float r;
    int pairs = bytes / 2 / sizeof(short);
    int i;
    for (i = 0; i < pairs; i++) {
        l = *mono * left + *held++;
        r = *mono++ * right + *held++;
        if ((int)l > SHRT_MAX) {
            *out = SHRT_MAX;
        } else if ((int)l < SHRT_MIN) {
            *out = SHRT_MIN;
        } else {
            *out = (short)l;
        }
        out++;
        if ((int)r > SHRT_MAX) {
            *out = SHRT_MAX;
        } else if ((int)r < SHRT_MIN) {
            *out = SHRT_MIN;
        } else {
            *out = (short)r;
        }
        out++;
    }
}

// a shorter write is dropped. MWRNA writes in blocks of as many bytes
#define MIN_WRITE_BYTES 32

// channel 1 is mixed over channel 0, unless each has a side to itself, so
// channel 0 must be written first
void mwsnd_write(MwSndPort *port, int ch, int pos, void *smpl, int nsmpl)
{
    void *data_1;
    DWORD bytes_1;
    void *data_2;
    DWORD bytes_2;
    LPDIRECTSOUNDBUFFER buffer;
    int bytes;
    int size;
    int offset;
#ifdef NGB_ARM64
    unsigned long address = 0;
#else
    unsigned int address = 0;
#endif
    unsigned int i;
    if (port->used == 0) {
        return;
    }
    buffer = port->buffer;
    if (buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    bytes = port->format.wBitsPerSample * nsmpl / CHAR_BIT;
    if (bytes < MIN_WRITE_BYTES) {
        return;
    }
    size = port->nch * bytes;
    offset = port->format.wBitsPerSample * pos / CHAR_BIT * port->nch;
    // @hack spelling: assemble the address of bytes_2 one byte at a time
    // instead of passing &bytes_2
    for (i = 0; i < sizeof(&bytes_2); i++) {
#ifdef NGB_ARM64
        address |= (unsigned long)&bytes_2 & (0xffUL << (i * 8));
#else
        address |= (unsigned int)&bytes_2 & (0xffU << (i * 8));
#endif
    }
    if (IDirectSoundBuffer_Lock(buffer, offset, size, &data_1, &bytes_1,
                                &data_2, (DWORD *)address, 0) != DS_OK) {
        mwRnaErrCallFunc(LOCK_FAILED_TEXT);
        return;
    }
    // MWRNA's writes stop at the buffer's end, so there is no second part
    if (port->nch == 1) {
        memcpy(data_1, smpl, bytes_1);
    } else if (port->nch == 2) {
        if (port->in_nch == 1) {
            if (port->pan[0] == MWRNA_PAN_CENTER) {
                mwsnd_copy_centred(data_1, smpl, bytes_1);
            } else {
                mwsnd_copy_panned(port, data_1, smpl, bytes_1);
            }
        } else if (port->pan[0] == MWRNA_PAN_LEFT &&
                   port->pan[1] == MWRNA_PAN_RIGHT) {
            if (ch == 0) {
                mwsnd_copy_to_channel(data_1, smpl, bytes_1);
            } else {
                mwsnd_copy_to_channel((short *)data_1 + 1, smpl, bytes_1);
            }
        } else if (ch == 0) {
            mwsnd_copy_panned(port, data_1, smpl, bytes_1);
        } else {
            mwsnd_mix_panned(port, data_1, smpl, bytes_1);
        }
    }
    if (IDirectSoundBuffer_Unlock(buffer, data_1, bytes_1, data_2, bytes_2) !=
        DS_OK) {
        mwRnaErrCallFunc(UNLOCK_FAILED_TEXT);
    }
}

void mwsnd_rewind(MwSndPort *port)
{
    port->rewind = 1;
}

// the ports' unk_60, which nothing calls
int mwsnd_zero_result(MwSndPort *port, int arg, int *res)
{
    *res = 0;
    return 0;
}

MwRnaSndInterface *mwsnd_get_interface(void)
{
    return (MwRnaSndInterface *)mwsnd_interface;
}

void mwsnd_set_mix_bins(MwSndPort *port, const DSMIXBINS *mixbins)
{
    if (port != 0) {
        IDirectSoundBuffer_SetMixBins(port->buffer, mixbins);
        port->mixbins_set = 1;
    }
}

void mwsnd_play_buffer(LPDIRECTSOUNDBUFFER buffer)
{
    DWORD status;
    LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    LARGE_INTEGER start;
    if (IDirectSoundBuffer_Play(buffer, 0, 0, DSBPLAY_LOOPING) != DS_OK) {
        mwRnaErrCallFunc(PLAY_FAILED_TEXT);
        return;
    }
    QueryPerformanceCounter(&start);
    IDirectSoundBuffer_GetStatus(buffer, &status);
    while (!(status & DSBSTATUS_PLAYING)) {
        QueryPerformanceFrequency(&frequency);
        frequency.QuadPart /= STATUS_WAIT_DIVISOR;
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart > frequency.QuadPart ||
            now.QuadPart <= start.QuadPart) {
            break;
        }
        IDirectSoundBuffer_GetStatus(buffer, &status);
    }
}

void mwsnd_close_port(MwSndPort *port)
{
    if (port->used == 0) {
        return;
    }
    // @hack redundant: test buffer again instead of relying on else, and store
    // to buffer and used even though memset clears them
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
    } else {
        mwsnd_stop_buffer(port->buffer);
    }
    if (port->buffer != 0) {
        IDirectSoundBuffer_Release(port->buffer);
        port->buffer = 0;
    }
    memset(port, 0, sizeof(*port));
    port->used = 0;
}

void mwSndPlay(MwSndPort *port)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    if (IDirectSoundBuffer_SetFrequency(port->buffer,
                                        mwsnd_get_frequency(port)) != DS_OK) {
        mwRnaErrCallFunc(PLAY_SET_FREQUENCY_FAILED_TEXT);
        return;
    }
    if (port->rewind == 1) {
        if (IDirectSoundBuffer_SetCurrentPosition(port->buffer, 0) != DS_OK) {
            mwRnaErrCallFunc(REWIND_FAILED_TEXT);
        }
        port->rewind = 0;
    }
    mwsnd_play_buffer(port->buffer);
}

// pan a mono port among the three front speakers. nothing reads ch
void mwsnd_pan_mix_bins(MwSndPort *port, int ch, int pan)
{
    DSMIXBINS mixbins;
    DSMIXBINVOLUMEPAIR volumes[3] = {{DSMIXBIN_FRONT_LEFT, 0},
                                     {DSMIXBIN_FRONT_RIGHT, 0},
                                     {DSMIXBIN_FRONT_CENTER, 0}};
    int left;
    int center;
    int right;
    // @hack redundant: the memset of mixbins, whose fields are set below
    memset(&mixbins, 0, sizeof(mixbins));
    if (port->ctrl3d == 1) {
        return;
    }
    if (port->pan[0] == pan) {
        return;
    }
    port->pan[0] = pan;
    left = mwsnd_pan_attenuations[MWSND_ABS(pan - MWRNA_PAN_LEFT)];
    center = mwsnd_pan_attenuations[MWSND_ABS(pan - MWRNA_PAN_CENTER)];
    right = mwsnd_pan_attenuations[MWSND_ABS(pan - MWRNA_PAN_RIGHT)];
    port->attenuation_offset = 0;
    mixbins.dwMixBinCount = sizeof(volumes) / sizeof(volumes[0]);
    volumes[0].lVolume = left;
    volumes[1].lVolume = right;
    volumes[2].lVolume = center;
    mixbins.lpMixBinVolumePairs = volumes;
    if (port->mixbins_set == 0) {
        mwsnd_set_mix_bins(port, &mixbins);
    } else {
        IDirectSoundBuffer_SetMixBinVolumes(port->buffer, &mixbins);
    }
}

// a position's side, from left to right, or its depth, from front to back
#define POSITION_MIN (-127)
#define POSITION_MAX 127

// pan a mono source across four corner speakers. each speaker attenuates the
// signal separately for horizontal distance and depth
void mwsnd_set_position(MwSndPort *port, int side, int depth)
{
    DSMIXBINS mixbins;
    DSMIXBINVOLUMEPAIR volumes[4] = {{DSMIXBIN_FRONT_LEFT, 0},
                                     {DSMIXBIN_FRONT_RIGHT, 0},
                                     {DSMIXBIN_BACK_LEFT, 0},
                                     {DSMIXBIN_BACK_RIGHT, 0}};
    int left;
    int right;
    int front;
    int back;
    int front_left;
    int front_right;
    int back_left;
    int back_right;
    int left_steps;
    int right_steps;
    int front_steps;
    int back_steps;
    // @hack redundant: the memset of mixbins, whose fields are set below
    memset(&mixbins, 0, sizeof(mixbins));
    if (port == 0) {
        return;
    }
    if (port->ctrl3d == 1) {
        return;
    }
    if (port->nch != 1) {
        mwRnaErrCallFunc(SET_POSITION_NOT_MONO_TEXT);
        return;
    }
    // @hack spelling: hold the steps in locals and read the back value after
    // the front sums, instead of reading each value where used
    left_steps = MWSND_ABS(side - POSITION_MIN);
    right_steps = MWSND_ABS(side - POSITION_MAX);
    front_steps = MWSND_ABS(depth - POSITION_MIN);
    back_steps = MWSND_ABS(depth - POSITION_MAX);
    left = mwsnd_position_attenuations[left_steps];
    right = mwsnd_position_attenuations[right_steps];
    front = mwsnd_position_attenuations[front_steps];
    front_left = front + left;
    front_right = front + right;
    back = mwsnd_position_attenuations[back_steps];
    back_left = back + left;
    back_right = back + right;
    if (front_left > 0) {
        front_left = 0;
    } else if (front_left < DSBVOLUME_MIN) {
        front_left = DSBVOLUME_MIN;
    }
    if (front_right > 0) {
        front_right = 0;
    } else if (front_right < DSBVOLUME_MIN) {
        front_right = DSBVOLUME_MIN;
    }
    if (back_left > 0) {
        back_left = 0;
    } else if (back_left < DSBVOLUME_MIN) {
        back_left = DSBVOLUME_MIN;
    }
    if (back_right > 0) {
        back_right = 0;
    } else if (back_right < DSBVOLUME_MIN) {
        back_right = DSBVOLUME_MIN;
    }
    volumes[0].lVolume = front_left;
    volumes[1].lVolume = front_right;
    volumes[2].lVolume = back_left;
    volumes[3].lVolume = back_right;
    mixbins.dwMixBinCount = sizeof(volumes) / sizeof(volumes[0]);
    mixbins.lpMixBinVolumePairs = volumes;
    if (port->mixbins_set == 0) {
        mwsnd_set_mix_bins(port, &mixbins);
    } else {
        IDirectSoundBuffer_SetMixBinVolumes(port->buffer, &mixbins);
    }
}

void mwsnd_set_pan(MwSndPort *port, int ch, int pan)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    if (port->ctrl3d == 1) {
        return;
    }
    port->pan_set = 1;
    if (port->nch == 1 && port->in_nch == 1) {
        mwsnd_pan_mix_bins(port, ch, pan);
    } else {
        mwsnd_keep_pan(port, ch, pan);
    }
}

void mwsnd_set_ex_prm(MwSndPort *port, int kind, int arg0, int arg1)
{
    switch (kind) {
    case MW_SB_EX_PRM_SFREQ:
        mwsnd_change_frequency(port, arg0);
        break;
    case MW_SB_EX_PRM_POSITION:
        mwsnd_set_position(port, arg0, arg1);
        break;
    }
}

void mwsnd_set_channels(MwSndPort *port, int nch)
{
    if (port->used == 0) {
        return;
    }
    if (port->buffer == 0) {
        mwRnaErrCallFunc(NULL_BUFFER_TEXT);
        return;
    }
    port->in_nch = nch;
    if (port->ctrl3d == 1) {
        return;
    }
    if (port->pan_set == 1 && nch == 1 && port->nch == 1) {
        // @bug logic: mwsnd_pan_mix_bins ignores a value equal to pan[0]. a pan
        // saved before switching to mono input never reaches the mix bins.
        // MWRNA avoids this case
        mwsnd_pan_mix_bins(port, 0, port->pan[0]);
    }
}
