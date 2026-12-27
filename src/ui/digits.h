// each digit has two sprites. the front keeps the caller's sprite color and the
// back uses the color argument. both inherit the other sprite settings. each
// call moves the sprite past the last digit and increments its draw order
#ifndef UI_DIGITS_H
#define UI_DIGITS_H

struct Sprite;

// both image sequences start with digits 0 through 9, followed by the prefix
// and two separators
#define DIGIT_BACK_IMAGE 0xab
#define DIGIT_FRONT_IMAGE 0x9e
#define DIGIT_PREFIX 10
#define DIGIT_LAST_SEPARATOR 11 // between a time's last two fields
#define DIGIT_SEPARATOR 12 // between any other two
// the image a caller sets its sprite up with. each digit sets its own
#define DIGITS_IMAGE 0x93

// the fields that a time shows. the first also counts the larger units that the
// format leaves out: the minutes of TIME_MINUTES_SECONDS count the hours too
enum TimeFormat {
    TIME_HOURS_MINUTES,
    TIME_HOURS_MINUTES_SECONDS,
    TIME_MINUTES_SECONDS,
    TIME_MINUTES_SECONDS_HUNDREDTHS,
    TIME_SECONDS_99, // seconds up to 99, and hundredths
    TIME_SECONDS_999,
    TIME_SECONDS_9999,
    TIME_FORMATS
};

// split time, in steps, into its hours, minutes, seconds and hundredths of a
// second. any of the four may be null
void time_split(unsigned int time, unsigned short *hours,
                unsigned short *minutes, unsigned short *seconds,
                unsigned short *hundredths);
// queue time in steps using the requested TimeFormat. fields normally have two
// digits. TIME_SECONDS_ formats omit leading zeros on seconds and cap them at
// the number in the format name. otherwise the first field stops at 99. minute
// and second totals wrap after 65535. return the number of digits and
// separators queued
unsigned char time_digits_queue(Sprite *sprite, unsigned int time,
                                unsigned char format, unsigned int color);
// queue up to digits decimal digits without leading zeros. overflow displays
// all nines. include DIGIT_PREFIX first if prefix is set. return the number
// queued including the prefix. a width above NUMBER_DIGITS (ui/number.h) queues
// nothing and returns 0
unsigned char number_digits_queue(Sprite *sprite, unsigned int value,
                                  unsigned char digits, unsigned int color,
                                  int prefix);

#endif
