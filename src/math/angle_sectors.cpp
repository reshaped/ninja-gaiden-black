#include "math/angle.h"

int angle_in_sectors(int angle, unsigned short mask)
{
    int result = 0;
    // with an eighth of a turn added, the quarter centred on n quarter turns
    // runs from n to n + 1 of them
    int at = (angle + ANGLE_TURN / 8) & (ANGLE_TURN - 1);
    if (at < ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_ABOUT(0)) {
            result = 1;
        }
    } else if (at < 2 * ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_ABOUT(1)) {
            result = 1;
        }
    } else if (at < 3 * ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_ABOUT(2)) {
            result = 1;
        }
    } else if (mask & ANGLE_SECTOR_QUARTER_ABOUT(3)) {
        result = 1;
    }
    at = angle & (ANGLE_TURN - 1);
    if (at < ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_FROM(0)) {
            result = 1;
        }
    } else if (at < 2 * ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_FROM(1)) {
            result = 1;
        }
    } else if (at < 3 * ANGLE_TURN / 4) {
        if (mask & ANGLE_SECTOR_QUARTER_FROM(2)) {
            result = 1;
        }
    } else if (mask & ANGLE_SECTOR_QUARTER_FROM(3)) {
        result = 1;
    }
    // with a sixteenth of a turn added, the eighth centred on n eighths runs
    // from n to n + 1 of them
    at = (angle + ANGLE_TURN / 16) & (ANGLE_TURN - 1);
    if (at < ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(0)) {
            result = 1;
        }
    } else if (at < 2 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(1)) {
            result = 1;
        }
    } else if (at < 3 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(2)) {
            result = 1;
        }
    } else if (at < 4 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(3)) {
            result = 1;
        }
    } else if (at < 5 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(4)) {
            result = 1;
        }
    } else if (at < 6 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(5)) {
            result = 1;
        }
    } else if (at < 7 * ANGLE_TURN / 8) {
        if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(6)) {
            result = 1;
        }
    } else if (mask & ANGLE_SECTOR_EIGHTH_ABOUT(7)) {
        result = 1;
    }
    return result;
}

int angle_in_bands(int angle, int mask)
{
    int result = 0;
    if (angle <= ANGLE_TURN / 6) {
        if (mask & ANGLE_BAND_SIXTH) {
            result = 1;
        }
    } else if (angle <= ANGLE_TURN / 3) {
        if (mask & ANGLE_BAND_THIRD) {
            result = 1;
        }
    } else if (mask & ANGLE_BAND_BEYOND) {
        result = 1;
    }
    return result;
}
