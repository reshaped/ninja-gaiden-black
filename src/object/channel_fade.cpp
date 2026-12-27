// the near and far thresholds keep a player hovering at the edge of earshot
// from restarting the fade every step

#include "file/pointer_word.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/feature.h"
#include "sound/play.h"
#include "unit/unit.h"

#define CHANNEL_FADE_FRAMES 120

// the file holds the fade state, so objects using the same record also share
// faded_in
struct ChannelFade {
    float near; // start fading in below this distance
    float far; // start fading out above this distance
    float distance; // last player distance, unused
    unsigned char faded_in;
};

int *channel_fade_feature_step(int index, int *feature)
{
    Unit *unit = &units[index];
    // @hack spelling: cache unit->file before reading feature[1]
    ModelFile *file = unit->file;
    int offset = feature[1];
    char *section = model_file_section_1(file);
    ChannelFade *fade;
    if (section) {
        fade = (ChannelFade *)(section + offset);
    } else {
        fade = WORD_AS_POINTER(ChannelFade *, offset);
    }
    float distance =
        vector_distance(&unit->positions[0], &units[0].positions[0]);
    if (unit->fresh) {
        for (int i = 0; i < SOUND_CHANNELS; i++) {
            if (index == channel_uses[i].unit) {
                channel_fade(i, 0, 0, 1);
            }
        }
        fade->faded_in = 0;
    }
    if (distance < fade->near && !fade->faded_in) {
        for (int i = 0; i < SOUND_CHANNELS; i++) {
            if (index == channel_uses[i].unit) {
                channel_fade(i, 0, 100, CHANNEL_FADE_FRAMES);
            }
        }
        fade->faded_in = 1;
    } else if (distance > fade->far && fade->faded_in == 1) {
        for (int i = 0; i < SOUND_CHANNELS; i++) {
            if (index == channel_uses[i].unit) {
                channel_fade(i, 100, 0, CHANNEL_FADE_FRAMES);
            }
        }
        fade->faded_in = 0;
    }
    fade->distance = distance;
    return feature + FEATURE_WORDS;
}
