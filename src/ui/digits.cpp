// the draw of numbers and times in digits

#include "math/float.h"
#include "ui/digits.h"
#include "ui/number.h"
#include "ui/sprite.h"

// in pixels, at a scale_x of 1
#define TIME_DIGIT_WIDTH 25.0F
#define TIME_SEPARATOR_WIDTH 14.0F

// @hack type: a struct of one unsigned short carries a clamped field. if (field
// > most) field = most clamps it without the struct
struct TimeField {
    unsigned short value;
};

static inline TimeField time_field_held(unsigned short value,
                                        unsigned short most)
{
    TimeField field = {value};
    TimeField limit = {most};
    return value > most ? limit : field;
}

unsigned char time_digits_queue(Sprite *sprite, unsigned int time,
                                unsigned char format, unsigned int color)
{
    // field widths in digits
    //
    // @hack redundant: two could serve every format. those that use three and
    // four set the seconds width and never read the hours and minutes widths
    unsigned char two[4] = {2, 2, 2, 2};
    unsigned char four[4] = {4, 4, 4, 2};
    unsigned char three[4] = {3, 3, 3, 2};
    unsigned short order = sprite->order;
    unsigned char queued = 0;
    unsigned int own_color = sprite->color;
    if (format >= TIME_FORMATS) {
        return 0;
    }
    unsigned short fields[4];
    unsigned short digits[4];
    unsigned char *widths;
    unsigned short first;
    unsigned short last;
    time_split(time, &fields[0], &fields[1], &fields[2], &fields[3]);
    // @bug logic: the tests use > 100, > 1000 or > 10000. at equality only the
    // first field is clamped. the remaining fields keep their values, so
    // 10000.50 seconds displays as 9999.50
    switch (format) {
    case TIME_HOURS_MINUTES:
        first = 0;
        last = 1;
        widths = two;
        if (fields[0] > 100) {
            fields[0] = 99;
            fields[1] = 59;
        }
        fields[0] = time_field_held(fields[0], 99).value;
        fields[1] = time_field_held(fields[1], 59).value;
        break;
    case TIME_HOURS_MINUTES_SECONDS:
        first = 0;
        last = 2;
        widths = two;
        if (fields[0] > 100) {
            fields[0] = 99;
            fields[1] = 59;
            fields[2] = 59;
        }
        fields[0] = time_field_held(fields[0], 99).value;
        fields[1] = time_field_held(fields[1], 59).value;
        fields[2] = time_field_held(fields[2], 59).value;
        break;
    case TIME_MINUTES_SECONDS:
        // @bug arithmetic: this case and the four after it keep the first
        // field's sum in 16 bits. past 65535 minutes, or 65535 seconds in a
        // TIME_SECONDS_ format, it starts again from 0
        fields[1] = fields[0] * 60 + fields[1];
        first = 1;
        last = 2;
        widths = two;
        if (fields[1] > 100) {
            fields[1] = 99;
            fields[2] = 59;
        }
        fields[1] = time_field_held(fields[1], 99).value;
        fields[2] = time_field_held(fields[2], 59).value;
        break;
    case TIME_MINUTES_SECONDS_HUNDREDTHS:
        fields[1] = fields[0] * 60 + fields[1];
        first = 1;
        last = 3;
        widths = two;
        if (fields[1] > 100) {
            fields[1] = 99;
            fields[2] = 59;
            fields[3] = 99;
        }
        fields[1] = time_field_held(fields[1], 99).value;
        fields[2] = time_field_held(fields[2], 59).value;
        fields[3] = time_field_held(fields[3], 99).value;
        break;
    case TIME_SECONDS_99:
        fields[2] = (fields[0] * 60 + fields[1]) * 60 + fields[2];
        first = 2;
        last = 3;
        if (fields[2] > 100) {
            fields[2] = 99;
            fields[3] = 99;
        }
        fields[2] = time_field_held(fields[2], 99).value;
        fields[3] = time_field_held(fields[3], 99).value;
        widths = three;
        three[2] = number_digits_split(digits, fields[2], 3);
        break;
    case TIME_SECONDS_999:
        fields[2] = (fields[0] * 60 + fields[1]) * 60 + fields[2];
        first = 2;
        last = 3;
        if (fields[2] > 1000) {
            fields[2] = 999;
            fields[3] = 99;
        }
        fields[2] = time_field_held(fields[2], 999).value;
        fields[3] = time_field_held(fields[3], 99).value;
        widths = three;
        three[2] = number_digits_split(digits, fields[2], 3);
        break;
    case TIME_SECONDS_9999:
        fields[2] = (fields[0] * 60 + fields[1]) * 60 + fields[2];
        first = 2;
        last = 3;
        if (fields[2] > 10000) {
            fields[2] = 9999;
            fields[3] = 99;
        }
        fields[2] = time_field_held(fields[2], 9999).value;
        fields[3] = time_field_held(fields[3], 99).value;
        widths = four;
        four[2] = number_digits_split(digits, fields[2], 4);
        break;
    }
    for (int field = first; field < last + 1; field++) {
        number_digits_split(digits, fields[field], widths[field]);
        queued += widths[field];
        for (int i = widths[field] - 1; i >= 0; i--) {
            int digit = digits[i];
            sprite->image = DIGIT_BACK_IMAGE + digit;
            sprite->color = color;
            sprite->order = order;
            sprite_queue(sprite);
            sprite->image = DIGIT_FRONT_IMAGE + digit;
            sprite->color = own_color;
            sprite->order = order + 1;
            sprite_queue(sprite);
            sprite->x += float_to_int(sprite->scale_x * TIME_DIGIT_WIDTH);
        }
        if (field < last) {
            if (field == last - 1) {
                sprite->image = DIGIT_BACK_IMAGE + DIGIT_LAST_SEPARATOR;
                sprite->color = color;
                sprite->order = order;
                sprite_queue(sprite);
                sprite->image = DIGIT_FRONT_IMAGE + DIGIT_LAST_SEPARATOR;
                sprite->color = own_color;
                sprite->order = order;
                sprite_queue(sprite);
                sprite->x +=
                    float_to_int(sprite->scale_x * TIME_SEPARATOR_WIDTH);
            } else {
                sprite->image = DIGIT_BACK_IMAGE + DIGIT_SEPARATOR;
                sprite->color = color;
                sprite->order = order;
                sprite_queue(sprite);
                sprite->image = DIGIT_FRONT_IMAGE + DIGIT_SEPARATOR;
                sprite->color = own_color;
                sprite->order = order;
                sprite_queue(sprite);
                sprite->x +=
                    float_to_int(sprite->scale_x * TIME_SEPARATOR_WIDTH);
            }
            queued++;
        }
    }
    return queued;
}

#define NUMBER_DIGIT_WIDTH 20.0F // in pixels, at a scale_x of 1

unsigned char number_digits_queue(Sprite *sprite, unsigned int value,
                                  unsigned char digits, unsigned int color,
                                  int prefix)
{
    unsigned short decimal[NUMBER_DIGITS];
    unsigned short order = sprite->order;
    unsigned char queued = 0;
    unsigned int own_color = sprite->color;
    int started = 0;
    if (digits > NUMBER_DIGITS) {
        return 0;
    }
    unsigned int power = 1;
    unsigned int most = 9;
    for (int i = 0; i < digits - 1; i++) {
        power *= 10;
        most += power * 9;
    }
    if (value > most) {
        value = most;
    }
    for (int i = digits - 1; i >= 0; i--) {
        decimal[i] = value / power;
        value -= decimal[i] * power;
        power /= 10;
    }
    // @hack spelling: the first pass of the loop queues the prefix. a statement
    // before the loop could queue it
    for (int i = digits; i >= 0; i--) {
        if (i < digits) {
            if (decimal[i] > 0 || started || i == 0) {
                started = 1;
                sprite->image = DIGIT_BACK_IMAGE + decimal[i];
                sprite->color = color;
                sprite->order = order;
                sprite_queue(sprite);
                sprite->image = DIGIT_FRONT_IMAGE + decimal[i];
                sprite->color = own_color;
                sprite->order = order + 1;
                sprite_queue(sprite);
                sprite->x += float_to_int(sprite->scale_x * NUMBER_DIGIT_WIDTH);
                queued++;
            }
        } else if (prefix) {
            sprite->image = DIGIT_BACK_IMAGE + DIGIT_PREFIX;
            sprite->color = color;
            sprite->order = order;
            sprite_queue(sprite);
            sprite->image = DIGIT_FRONT_IMAGE + DIGIT_PREFIX;
            sprite->color = own_color;
            sprite->order = order + 1;
            sprite_queue(sprite);
            sprite->x += float_to_int(sprite->scale_x * NUMBER_DIGIT_WIDTH);
            queued++;
        }
    }
    return queued;
}
