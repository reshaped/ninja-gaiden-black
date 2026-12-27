// a text measured by its id, and the effect of a label on each character

#include <math.h>
#include <stdlib.h>
#include "game/boot.h"
#include "math/float.h"
#include "math/vector.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "ui/tween.h"

#define MEASURED_ORDER 0x1cc // label_measure doesn't read it

int text_measure(int *width, int *height, unsigned int id)
{
    unsigned short group = id >> TEXT_GROUP_SHIFT;
    if (group >= TEXT_GROUPS) {
        return -1;
    }
    // @hack type: the test reads only the low byte of language. it could
    // compare language != LANGUAGE_JAPANESE
    unsigned char read_language;
    if ((unsigned char)language != LANGUAGE_JAPANESE) {
        read_language = TEXT_OTHER;
    } else {
        read_language = TEXT_JAPANESE;
    }
    const char *text = text_for(id, read_language);
    if (!text) {
        return -1;
    }
    int font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        font = FONT_FULL_WIDTH;
    }
    Label label;
    label_init(&label, text, 0, 0, MEASURED_ORDER, font);
    label.line_limit = LABEL_ALL_LINES;
    Vector box;
    int result = label_measure(&box, &label);
    // @bug uninitialized: for a text of LABEL_ALL_LINES line breaks or more,
    // label_measure returns -1 without setting box. the width and the height
    // are then whatever the stack held
    if (width) {
        *width = float_to_int(ceil(box.z));
    }
    if (height) {
        *height = float_to_int(ceil(box.w));
    }
    return result;
}

int label_effect_apply(LabelEffect *effect, unsigned int index, Sprite *sprite)
{
    TextBoxTween *tween = effect->tween;
    switch (tween->curve) {
    case TWEEN_REVEAL:
        if (effect->shown < index) {
            int length = tween->steps + effect->wait;
            if (length < 0) {
                length = 0;
            }
            if (effect->steps < length) {
                return 0;
            }
            if (effect->steps == length) {
                effect->shown++;
                effect->steps = 0;
                sprite->alpha *= 0.0F;
            }
        } else if (effect->shown == index) {
            // @bug arithmetic: @W- can make tween->steps + effect->wait
            // nonpositive. zero causes division by zero and a negative sum
            // gives a negative alpha scale
            float scale = 1.0F / (tween->steps + effect->wait);
            sprite->alpha *= scale * effect->steps;
        }
        return 1;
    case TWEEN_SHAKE:
        if (rand() % tween->steps == 0) {
            sprite->x +=
                (int)((rand() / (RAND_MAX + 1.0F) - 0.5F) * tween->steps);
            sprite->y +=
                (int)((rand() / (RAND_MAX + 1.0F) - 0.5F) * tween->steps);
        }
        return 1;
    case TWEEN_STILL:
        return 1;
    }
    return 0;
}
