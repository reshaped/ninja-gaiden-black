// movie time advances with the system clock. as audio drifts, the audio clock
// adjusts the base time to bring the two back into sync

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/uty.h"
#include "sofdec/sfd/audio_clock/text.inc"

// base_system's value while the clock has no base
#define NO_BASE (-1)

// a log of each sync, which nothing in this build gives a buffer
int sfd_clock_log_size = 0;
char *sfd_clock_log_buffer = 0;
char *sfd_clock_log_body; // the log's first line past its header
char *sfd_clock_log_next; // where the log's next line goes

// the clock last synced. nothing in this build reads it
SfdAudioClock *sfd_clock_last;

void sfd_audio_clock_set_decoding(SfdAudioClock *clock, int decoding)
{
    clock->audio_decoding = decoding;
}

void sfd_audio_clock_set_on(SfdAudioClock *clock, int on)
{
    clock->on = on;
}

void sfd_audio_clock_set_average_limit(SfdAudioClock *clock,
                                       SfdClockTime *limit)
{
    clock->average_limit = *limit;
}

void sfd_audio_clock_set_excess_limit(SfdAudioClock *clock, SfdClockTime *limit)
{
    clock->excess_limit = *limit;
}

void sfd_audio_clock_set_first_offset(SfdAudioClock *clock,
                                      SfdClockTime *offset)
{
    clock->first_offset = *offset;
}

void sfd_audio_clock_set_next_offset(SfdAudioClock *clock, SfdClockTime *offset)
{
    clock->next_offset = *offset;
}

void sfd_audio_clock_set_movave_count(SfdAudioClock *clock, int count)
{
    if (count > 0) {
        // @bug memory: with a count above SFD_MOVAVE_HISTORY, the average
        // writes past movave_history, into master_time and on
        clock->movave_count = count;
    }
}

void sfd_audio_clock_set_pause(SfdAudioClock *clock, int on)
{
    clock->pastat = on;
}

void sfd_audio_clock_add_step(SfdAudioClock *clock, SfdClockTime *step)
{
    if (clock->audio_decoding == 0) {
        clock->out_time.time += clock->out_time.unit * step->time / step->unit;
    }
}

static void sfd_clock_log_start(void)
{
    char header[] = LOG_HEADER_TEXT;
    if (sfd_clock_log_buffer != 0) {
        memset(sfd_clock_log_buffer, 0, sfd_clock_log_size);
        sfd_clock_log_next = sfd_clock_log_buffer;
        strcpy(sfd_clock_log_next, header);
        sfd_clock_log_next += strlen(header);
        sfd_clock_log_body = sfd_clock_log_next;
    }
}

#define LOG_LINE_SIZE 256
// resume logging at the start of the log body when at most this many bytes
// remain
#define LOG_END_ROOM 1024

static void sfd_clock_log(SfdAudioClock *clock)
{
    char line[LOG_LINE_SIZE];
    int length;
    if (sfd_clock_log_buffer == 0) {
        return;
    }
    length = sprintf(
        line, LOG_LINE_FORMAT_TEXT, clock,
        (int)(clock->help_time.time / clock->help_time.unit),
        UTY_MulAbDivC(SFD_MILLISECOND_UNIT, (int)clock->help_time.time,
                      (int)clock->help_time.unit),
        (int)(clock->help_time.time >> 32), (int)clock->help_time.time,
        (int)clock->help_time.time & INT_MAX, (int)clock->mt_max,
        (int)clock->master_time.time, (int)clock->out_time.time,
        (int)(clock->master_time.time - clock->out_time.time),
        (int)(clock->mt_max - clock->out_time.time), clock->diff_l_max,
        clock->diff_l_min, clock->diff_a_max, clock->diff_a_min, clock->pastat,
        clock->adjmode, clock->resethist, clock->excesserr, clock->adj_limit,
        clock->adj_front, clock->adj_rear, clock->movave_1st, clock->movave_2nd,
        sfd_adxt_last_stat);
    strcpy(sfd_clock_log_next, line);
    sfd_clock_log_next += length;
    if (sfd_clock_log_next >=
        sfd_clock_log_buffer + sfd_clock_log_size - LOG_END_ROOM) {
        sfd_clock_log_next = sfd_clock_log_body;
    }
}

// in microseconds, a vertical blank at 59.94 a second
#define AVERAGE_LIMIT_DEFAULT 16683
#define EXCESS_LIMIT_DEFAULT 200000 // in microseconds

void sfd_audio_clock_reset(SfdAudioClock *clock)
{
    memset(clock, 0, sizeof(*clock));
    clock->on = 1;
    // @hack redundant: the 0s and the history, which the memset has cleared
    clock->pastat = 0;
    clock->adjmode = 0;
    clock->audio_decoding = 1;
    clock->movave_count = SFD_MOVAVE_DEFAULT;
    memset(clock->movave_history, 0, sizeof(clock->movave_history));
    clock->movave_index = 0;
    clock->master_time.time = 0;
    clock->master_time.unit = SFD_NO_UNIT;
    clock->help_time.time = 0;
    clock->help_time.unit = SFD_NO_UNIT;
    clock->out_time.time = 0;
    clock->out_time.unit = SFD_NO_UNIT;
    clock->average_limit.time = AVERAGE_LIMIT_DEFAULT;
    clock->average_limit.unit = SFD_MICROSECOND_UNIT;
    clock->excess_limit.time = EXCESS_LIMIT_DEFAULT;
    clock->excess_limit.unit = SFD_MICROSECOND_UNIT;
    clock->first_offset.time = 0;
    clock->first_offset.unit = SFD_MICROSECOND_UNIT;
    clock->next_offset.time = 0;
    clock->next_offset.unit = SFD_MICROSECOND_UNIT;
    clock->base_system = NO_BASE;
    clock->base_time = 0;
    clock->mt_max = 0;
    clock->adj_limit = 0;
    clock->adj_front = 0;
    clock->adj_rear = 0;
    clock->resethist = 0;
    clock->excesserr = 0;
    clock->movave_1st = 0;
    clock->movave_2nd = 0;
    clock->diff_l_max = 0;
    clock->diff_l_min = 0;
    clock->diff_a_max = 0;
    clock->diff_a_min = 0;
    sfd_clock_log_start();
}

// keep drift in the history, and return the history's average. an entry not yet
// filled counts as 0
static int sfd_clock_average_add(SfdAudioClock *clock, int drift)
{
    int i;
    int sum;
    int average;
    clock->movave_history[clock->movave_index % clock->movave_count] = drift;
    clock->movave_index++;
    sum = 0;
    for (i = 0; i < clock->movave_count; i++) {
        sum += clock->movave_history[i];
    }
    average = sum / clock->movave_count;
    clock->movave_1st = average;
    clock->movave_2nd = average;
    return average;
}

// take adjust, by which the base has moved, off each drift in the history
static void sfd_clock_average_sub(SfdAudioClock *clock, int adjust)
{
    int i;
    int sum;
    for (i = 0; i < clock->movave_count; i++) {
        clock->movave_history[i] -= adjust;
    }
    sum = 0;
    for (i = 0; i < clock->movave_count; i++) {
        sum += clock->movave_history[i];
    }
    clock->movave_2nd = sum / clock->movave_count;
}

// the movie's time by the system's clock, in the audio's unit. it is 0 while
// the clock has no base
#define CLOCK_TIME(clock, audio, system)                                       \
    ((clock)->base_system == NO_BASE                                           \
         ? 0                                                                   \
         : ((system)->time - (clock)->base_system) * (audio)->unit /           \
                   (system)->unit +                                            \
               (clock)->base_time)

void sfd_audio_clock_sync(SfdAudioClock *clock, SfdClockTime *audio,
                          SfdClockTime *system, SfdClockTime *out)
{
    __int64 now;
    __int64 drift;
    __int64 average;
    __int64 limit;
    int lead;
    if (system->unit == SFD_NO_UNIT || clock->on == 0) {
        *out = *audio;
        return;
    }
    audio->time = clock->mt_max > audio->time ? clock->mt_max : audio->time;
    if (clock->pastat == 1) {
        clock->adjmode = 0;
    } else if (clock->adjmode == 0) {
        __int64 offset;
        // when audio advances, start adjusting from the audio time plus the
        // start or resume offset. if decoding ends first, keep the current base
        if (audio->time > clock->mt_max) {
            clock->adjmode = 1;
            if (clock->base_system == NO_BASE) {
                offset = clock->first_offset.time * audio->unit /
                         clock->first_offset.unit;
            } else {
                offset = clock->next_offset.time * audio->unit /
                         clock->next_offset.unit;
            }
            clock->base_system = system->time;
            clock->base_time = audio->time + offset;
            memset(clock->movave_history, 0, sizeof(clock->movave_history));
            clock->movave_index = 0;
            clock->resethist++;
        } else if (clock->audio_decoding == 0) {
            clock->adjmode = 1;
        }
    }
    // @hack redundant: the greater of mt_max and the time, which the raise
    // above has made the time
    clock->mt_max = clock->mt_max > audio->time ? clock->mt_max : audio->time;
    now = CLOCK_TIME(clock, audio, system);
    if (clock->adjmode == 0) {
        // if movie time passes mt_max, hold it at mt_max while decoding or at
        // out_time after decoding ends. sfd_audio_clock_add_step advances
        // out_time
        if (now > clock->mt_max) {
            if (clock->audio_decoding != 0) {
                clock->base_system = system->time;
                clock->base_time = clock->mt_max;
            } else {
                clock->base_system = system->time;
                clock->base_time = clock->out_time.time;
            }
            clock->adj_limit++;
        }
    } else if (clock->audio_decoding == 1) {
        __int64 offset;
        drift = audio->time - now;
        // past the excess limit, the movie's time jumps to the audio's
        if ((drift < 0 ? now - audio->time : drift) >
            clock->excess_limit.time * audio->unit / clock->excess_limit.unit) {
            clock->base_system = system->time;
            clock->base_time = audio->time;
            memset(clock->movave_history, 0, sizeof(clock->movave_history));
            clock->movave_index = 0;
            clock->resethist++;
            clock->excesserr++;
        } else {
            average = sfd_clock_average_add(clock, (int)(audio->time - now));
            // @bug arithmetic: if average_limit converts to 0 audio ticks, any
            // nonzero average drift causes division by 0
            limit = clock->average_limit.time * audio->unit /
                    clock->average_limit.unit;
            // move the base toward the audio in steps of half the limit. take
            // one fewer step than fits in the absolute average drift
            if ((average < 0 ? -average : average) > limit) {
                if (average > limit) {
                    offset = average * 2 / limit - 1;
                    clock->adj_front += (int)offset;
                } else {
                    offset = average * 2 / limit + 1;
                    clock->adj_rear -= (int)offset;
                }
                offset = offset * limit / 2;
                clock->base_system = system->time;
                clock->base_time = offset + now;
                sfd_clock_average_sub(clock, (int)offset);
            }
        }
    }
    out->time = CLOCK_TIME(clock, audio, system);
    out->unit = audio->unit;
    if (out->time < clock->out_time.time) {
        *out = clock->out_time;
    }
    clock->master_time = *audio;
    clock->help_time = *system;
    clock->out_time = *out;
    lead = (int)(audio->time - out->time);
    if (clock->adjmode == 0) {
        clock->diff_l_max = clock->diff_l_max > lead ? clock->diff_l_max : lead;
        clock->diff_l_min = clock->diff_l_min < lead ? clock->diff_l_min : lead;
    } else {
        clock->diff_a_max = clock->diff_a_max > lead ? clock->diff_a_max : lead;
        clock->diff_a_min = clock->diff_a_min < lead ? clock->diff_a_min : lead;
    }
    sfd_clock_last = clock;
    sfd_clock_log(clock);
}
