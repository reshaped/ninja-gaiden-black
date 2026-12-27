// the chapters without a number

#include "game/chapter.h"
#include "ui/results.h"

int chapter_is_unnumbered(unsigned char chapter)
{
    int result = 0;
    // the >= test covers both CHAPTER_END and CHAPTER_NONE
    if (chapter >= CHAPTER_END || chapter == CHAPTER_END_QUALIFIED) {
        result = 1;
    }
    return result;
}
