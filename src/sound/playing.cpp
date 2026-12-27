#include "sound/channel.h"
#include "sound/play.h"
#include "sound/stream.h"

int sound_is_playing(int sound, int unit)
{
    int result = 0;
    if (sound != SOUND_NONE) {
        if ((unsigned int)sound >= SOUND_STREAM) {
            sound -= SOUND_STREAM;
            int in_use[SOUND_STREAMS];
            stream_sounds_in_use(in_use);
            for (int i = 0; i < SOUND_STREAMS; i++) {
                if (in_use[i] && sound == stream_uses[i].sound) {
                    result = 1;
                    break;
                }
            }
        } else {
            for (int i = 0; i < SOUND_CHANNELS; i++) {
                if (channels[i].buffer && sound == channel_uses[i].sound &&
                    (unit >= SOUND_NO_UNIT || unit == channel_uses[i].unit)) {
                    result = 1;
                    break;
                }
            }
        }
    }
    return result;
}
