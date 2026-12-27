// silent audio ports that track playback time

#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include "adx/mwrna.h"
#include "adx/rnadmy.h"
#include "adx/rnadmy/text.inc"

// dummy buffer length in samples per channel. playback wraps here
#define BUFFER_SAMPLES 0x4000

#define SAMPLES_PER_USEC 0.0441 // 44,100 a second

// the calls in rnadmy_interface and rnadmy_port_functions
void rnadmy_set_channels(RnaDmyPort *port, int nch);
void rnadmy_set_bits(RnaDmyPort *port, int bps);
void rnadmy_set_volume(RnaDmyPort *port, int vol);
void rnadmy_set_pan(RnaDmyPort *port, int ch, int pan);
void rnadmy_set_balance(RnaDmyPort *port, int balance);
void rnadmy_set_ex_prm(RnaDmyPort *port, int kind, int arg0, int arg1);
void rnadmy_write(RnaDmyPort *port, int ch, int pos, void *smpl, int nsmpl);
void rnadmy_rewind(RnaDmyPort *port, int arg);
int rnadmy_get_volume(RnaDmyPort *port);
int rnadmy_get_pan(RnaDmyPort *port, int ch);
int rnadmy_get_balance(RnaDmyPort *port);
void rnadmy_init(void *obj);
void rnadmy_finish(void);
MwRnaSnd *rnadmy_open_port(int nch);
void rnadmy_close_port(RnaDmyPort *port);
void rnadmy_play(RnaDmyPort *port);
void rnadmy_stop(RnaDmyPort *port);
int rnadmy_get_buffer_samples(RnaDmyPort *port);
int rnadmy_get_position(RnaDmyPort *port, int arg);
void rnadmy_set_frequency(RnaDmyPort *port, int sfreq);
int rnadmy_get_frequency(RnaDmyPort *port);
int rnadmy_get_bits(RnaDmyPort *port);
int rnadmy_set_start_at_stop(RnaDmyPort *port);

const char *const volatile rnadmy_build = RNADMY_BUILD_TEXT;

MwRnaSndInterface rnadmy_interface = {
#include "adx/rnadmy/rnadmy_interface.inc"
};

// laid out as a MwRnaSndFunctions
void *rnadmy_port_functions[sizeof(MwRnaSndFunctions) / sizeof(void *)] = {
    0,
    0,
    0,
    rnadmy_close_port,
    rnadmy_play,
    rnadmy_stop,
    rnadmy_get_buffer_samples,
    rnadmy_set_channels,
    rnadmy_get_position,
    rnadmy_set_frequency,
    rnadmy_get_frequency,
    rnadmy_set_bits,
    rnadmy_get_bits,
    rnadmy_set_volume,
    rnadmy_get_volume,
    rnadmy_set_pan,
    rnadmy_get_pan,
    rnadmy_set_balance,
    rnadmy_get_balance,
    rnadmy_set_ex_prm,
    rnadmy_get_ex_prm,
    rnadmy_write,
    rnadmy_rewind,
    rnadmy_get_trns_stat,
    rnadmy_set_start_at_stop,
    rnadmy_nothing,
};

RnaDmyPort rnadmy_ports[RNADMY_PORT_MAX];

void rnadmy_set_channels(RnaDmyPort *port, int nch)
{
}

void rnadmy_set_bits(RnaDmyPort *port, int bps)
{
}

void rnadmy_set_volume(RnaDmyPort *port, int vol)
{
}

void rnadmy_set_pan(RnaDmyPort *port, int ch, int pan)
{
}

void rnadmy_set_balance(RnaDmyPort *port, int balance)
{
}

void rnadmy_set_ex_prm(RnaDmyPort *port, int kind, int arg0, int arg1)
{
}

void rnadmy_write(RnaDmyPort *port, int ch, int pos, void *smpl, int nsmpl)
{
}

void rnadmy_rewind(RnaDmyPort *port, int arg)
{
}

int rnadmy_get_volume(RnaDmyPort *port)
{
    return 0;
}

int rnadmy_get_pan(RnaDmyPort *port, int ch)
{
    return 0;
}

int rnadmy_get_balance(RnaDmyPort *port)
{
    return 0;
}

int rnadmy_nothing(RnaDmyPort *port)
{
    return 0;
}

#define SECONDS_PER_USEC 0.000001F

unsigned int rnadmy_clock(void)
{
    LARGE_INTEGER count;
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency)) {
        return 0;
    }
    QueryPerformanceCounter(&count);
    // @bug arithmetic: 32 bits of microseconds wrap every 71.6 minutes, and
    // each port's play position jumps as they do
    return (unsigned int)(count.QuadPart /
                          (frequency.QuadPart * SECONDS_PER_USEC));
}

void rnadmy_init(void *obj)
{
    int i;
    // @hack redundant: two reads of rnadmy_build, which nothing uses, and
    // the volatile that keeps them
    rnadmy_build;
    rnadmy_build;
    for (i = 0; i < RNADMY_PORT_MAX; i++) {
        rnadmy_ports[i].used = 0;
    }
}

void rnadmy_finish(void)
{
    int i;
    for (i = 0; i < RNADMY_PORT_MAX; i++) {
        rnadmy_ports[i].used = 0;
    }
}

#define DEFAULT_SFREQ 44100

MwRnaSnd *rnadmy_open_port(int nch)
{
    RnaDmyPort *port = 0;
    int i;
    for (i = 0; i < RNADMY_PORT_MAX; i++) {
        if (rnadmy_ports[i].used == 0) {
            port = &rnadmy_ports[i];
            break;
        }
    }
    // @bug memory: with every port in use, these stores go through a null port.
    // MWRNA opens a port for each renderer, and has no more renderers than
    // there are ports
    port->start = 0;
    port->stop = 0;
    port->played = 0;
    port->start_at_stop = 0;
    port->snd.vtbl = (const MwRnaSndFunctions *)rnadmy_port_functions;
    port->frequency = DEFAULT_SFREQ;
    port->buffer_samples = BUFFER_SAMPLES;
    port->used = 1;
    return &port->snd;
}

void rnadmy_close_port(RnaDmyPort *port)
{
    memset(port, 0, sizeof(RnaDmyPort));
    // @hack redundant: the store to used, which the memset has cleared
    port->used = 0;
}

static unsigned int rnadmy_now_usec(void)
{
    unsigned int now = 0;
    if (mwg_rna_clock != 0) {
        now = mwg_rna_clock();
    }
    return now;
}

void rnadmy_play(RnaDmyPort *port)
{
    unsigned int now = rnadmy_now_usec();
    if (port->start_at_stop == 1) {
        port->start = port->stop;
        return;
    }
    port->start = (int)(now * SAMPLES_PER_USEC);
}

void rnadmy_stop(RnaDmyPort *port)
{
    unsigned int now = rnadmy_now_usec();
    port->stop = (int)(now * SAMPLES_PER_USEC);
}

int rnadmy_get_buffer_samples(RnaDmyPort *port)
{
    return BUFFER_SAMPLES;
}

int rnadmy_get_position(RnaDmyPort *port, int arg)
{
    unsigned int now = rnadmy_now_usec();
    port->played = (int)(now * SAMPLES_PER_USEC) - port->start;
    return port->played % port->buffer_samples;
}

void rnadmy_set_frequency(RnaDmyPort *port, int sfreq)
{
    port->frequency = sfreq;
}

int rnadmy_get_frequency(RnaDmyPort *port)
{
    return port->frequency;
}

#define SAMPLE_BITS 16

int rnadmy_get_bits(RnaDmyPort *port)
{
    return SAMPLE_BITS;
}

void rnadmy_get_ex_prm(RnaDmyPort *port, int kind, int *res0, int *res1)
{
    *res0 = 0;
    *res1 = 0;
}

int rnadmy_get_trns_stat(RnaDmyPort *port, int ch)
{
    return 1;
}

int rnadmy_set_start_at_stop(RnaDmyPort *port)
{
    port->start_at_stop = 1;
    return 0;
}
