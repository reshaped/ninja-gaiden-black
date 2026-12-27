// Sofdec subtitle channel 0 carries both subtitles and controller rumble

#include "game/boot.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "movie/player.h"
#include "ui/text_box.h"

// MJ followed by four digits selects a Japanese subtitle. MA selects English
#define CUE_SUBTITLE 'M'
#define CUE_JAPANESE 'J'
#define CUE_ENGLISH 'A'
#define CUE_SUBTITLE_DIGITS 4
// V followed by three digits selects a rumble relative to kind 0x22f
#define CUE_RUMBLE 'V'
#define CUE_RUMBLE_DIGITS 3
#define CUE_RUMBLE_KIND_FIRST 0x22f

#define CUE_LANGUAGE_NONE (-1)

int cue_number(const char *text);

void movie_cues_run(void)
{
    const char *cue = movie_cue_text;
    bool done = false;
    while (!done) {
        switch (*cue++) {
        case CUE_SUBTITLE: {
            int subtitle_language;
            if (*cue == CUE_ENGLISH) {
                subtitle_language = LANGUAGE_ENGLISH;
            } else if (*cue == CUE_JAPANESE) {
                subtitle_language = LANGUAGE_JAPANESE;
            } else {
                subtitle_language = CUE_LANGUAGE_NONE;
            }
            // @hack spelling: both branches advance past the language letter
            if (subtitle_language == CUE_LANGUAGE_NONE) {
                cue++;
            } else {
                int id = cue_number(++cue);
                if ((language == LANGUAGE_JAPANESE &&
                     subtitle_language == LANGUAGE_JAPANESE) ||
                    (language == LANGUAGE_ENGLISH &&
                     subtitle_language == LANGUAGE_ENGLISH)) {
                    subtitle_open(id);
                }
            }
            cue += CUE_SUBTITLE_DIGITS;
            break;
        }
        case CUE_RUMBLE:
            rumble_request_set(player_pads[0],
                               CUE_RUMBLE_KIND_FIRST + cue_number(cue),
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, NULL);
            cue += CUE_RUMBLE_DIGITS;
            break;
        default:
            done = true;
            break;
        }
    }
}

// read the whole decimal prefix, even past the cue's field width
int cue_number(const char *text)
{
    int digits = 0;
    int value = 0;
    int scale = 1;
    while (text[digits] >= '0' && text[digits] <= '9') {
        digits++;
        scale *= 10;
    }
    // @hack redundant: scale /= 10 alone can replace the tests for no digits
    // and for one digit
    if (scale >= 10) {
        if (scale == 10) {
            scale = 1;
        } else {
            scale /= 10;
        }
        for (; digits > 0; digits--) {
            value += (*text - '0') * scale;
            scale /= 10;
            text++;
        }
    }
    return value;
}
