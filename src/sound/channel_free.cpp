// return the first slot that was free before stopping any sounds

#include <string.h>
#include "sound/channel.h"

int channel_find_free_and_stop_oldest(void)
{
    int first_free = -1;
    int busy = 0;
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        if (!channels[i].buffer) {
            if (first_free == -1) {
                first_free = i;
            }
        } else {
            busy++;
        }
    }
    int excess = busy - SOUND_CHANNELS_BUSY;
    if (excess > 0) {
        int oldest_age = 0;
        int oldest = -1;
        // @hack redundant: channel_stop resets age to zero, so the age test
        // already excludes stopped channels
        char stopped[SOUND_CHANNELS];
        memset(stopped, 0, sizeof stopped);
        for (int n = 0; n < excess; n++) {
            int i = 0;
            do {
                SoundChannel *channel = &channels[i];
                if (channel->buffer && !channel->play_flags && !stopped[i] &&
                    oldest_age < channel->age) {
                    oldest_age = channel->age;
                    oldest = i;
                }
                i++;
            } while (i < SOUND_CHANNELS);
            if (oldest != -1) {
                channel_stop(oldest);
                oldest_age = 0;
                stopped[oldest] = 1;
                oldest = -1;
            }
        }
    }
    return first_free;
}
