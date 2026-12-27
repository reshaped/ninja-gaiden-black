// UTC and local time on the console

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/error.h"
#include "xboxkrnl/rtl.h"

// what GetTimeZoneInformation returns
#define TIME_ZONE_ID_UNKNOWN 0
#define TIME_ZONE_ID_STANDARD 1
#define TIME_ZONE_ID_DAYLIGHT 2
#define TIME_ZONE_ID_INVALID 0xffffffff

#define SECONDS_PER_MINUTE 60

// Win32's time zone. a bias is the minutes its local time is behind UTC. the
// two dates are the cutovers at which standard and daylight time begin
typedef struct TIME_ZONE_INFORMATION {
    long Bias;
    unsigned short StandardName[32];
    SYSTEMTIME StandardDate;
    long StandardBias; // added to Bias in standard time
    unsigned short DaylightName[32];
    SYSTEMTIME DaylightDate;
    long DaylightBias; // added to Bias in daylight time
} TIME_ZONE_INFORMATION;

// a zone name's characters in the user settings. a full one has no null
#define TIME_ZONE_NAME_LENGTH 4

// a cutover as the user settings keep it
typedef struct XBOX_TIMEZONE_DATE {
    unsigned char Month;
    unsigned char Day;
    unsigned char DayOfWeek;
    unsigned char Hour;
} XBOX_TIMEZONE_DATE;

// the console's user settings, which XQueryValue gives whole for XC_MAX_OS
typedef struct XBOX_USER_SETTINGS {
    unsigned long Checksum;
    long TimeZoneBias;
    unsigned char TimeZoneStdName[TIME_ZONE_NAME_LENGTH];
    unsigned char TimeZoneDltName[TIME_ZONE_NAME_LENGTH];
    unsigned long Reserved1[2];
    XBOX_TIMEZONE_DATE TimeZoneStdDate;
    XBOX_TIMEZONE_DATE TimeZoneDltDate;
    unsigned long Reserved2[2];
    long TimeZoneStdBias;
    long TimeZoneDltBias;
    unsigned long unk_30[10];
    unsigned long MiscFlags; // XC_MISC_FLAG_ bits
    unsigned char unk_5c[0xa4];
} XBOX_USER_SETTINGS;

// widen a zone's name into wide, and end it with a null
void XboxTimeZoneNameToWstr(const unsigned char *name, unsigned short *wide)
{
    int i;

    for (i = 0; i < TIME_ZONE_NAME_LENGTH; i++) {
        *wide++ = *name++;
    }
    *wide = 0;
}

void XboxTimeZoneDateToSystemTime(const XBOX_TIMEZONE_DATE *date,
                                  SYSTEMTIME *time)
{
    memset(time, 0, sizeof(*time));
    time->wMonth = date->Month;
    time->wDay = date->Day;
    time->wDayOfWeek = date->DayOfWeek;
    time->wHour = date->Hour;
}

// read the console's time zone, and whether its owner lets it keep daylight
// time. daylight_allowed may be null. it returns the Win32 error of the read
unsigned long XapipQueryTimeZoneInformation(TIME_ZONE_INFORMATION *zone,
                                            BOOL *daylight_allowed)
{
    unsigned long type;
    // @hack type: a byte buffer and a settings pointer stand in for one
    // XBOX_USER_SETTINGS local
    unsigned char buffer[sizeof(XBOX_USER_SETTINGS)];
    XBOX_USER_SETTINGS *settings = (XBOX_USER_SETTINGS *)buffer;
    unsigned long error =
        XQueryValue(XC_MAX_OS, &type, buffer, sizeof(buffer), 0);
    if (error) {
        return error;
    }
    zone->Bias = settings->TimeZoneBias;
    XboxTimeZoneNameToWstr(settings->TimeZoneStdName, zone->StandardName);
    XboxTimeZoneNameToWstr(settings->TimeZoneDltName, zone->DaylightName);
    XboxTimeZoneDateToSystemTime(&settings->TimeZoneStdDate,
                                 &zone->StandardDate);
    XboxTimeZoneDateToSystemTime(&settings->TimeZoneDltDate,
                                 &zone->DaylightDate);
    zone->StandardBias = settings->TimeZoneStdBias;
    zone->DaylightBias = settings->TimeZoneDltBias;
    if (daylight_allowed) {
        *daylight_allowed = !(settings->MiscFlags & XC_MISC_FLAG_DONT_USE_DST);
    }
    return ERROR_SUCCESS;
}

void __stdcall GetSystemTime(SYSTEMTIME *time)
{
    LARGE_INTEGER now;
    TIME_FIELDS fields;

    KeQuerySystemTime(&now);
    RtlTimeToTimeFields(&now, &fields);
    time->wYear = fields.Year;
    time->wMonth = fields.Month;
    time->wDayOfWeek = fields.Weekday;
    time->wDay = fields.Day;
    time->wHour = fields.Hour;
    time->wMinute = fields.Minute;
    time->wSecond = fields.Second;
    time->wMilliseconds = fields.Milliseconds;
}

unsigned long __stdcall GetTickCount(void)
{
    return KeTickCount;
}

BOOL __stdcall FileTimeToSystemTime(const FILETIME *file_time, SYSTEMTIME *time)
{
    LARGE_INTEGER value;
    TIME_FIELDS fields;

    value.LowPart = file_time->dwLowDateTime;
    value.HighPart = file_time->dwHighDateTime;
    RtlTimeToTimeFields(&value, &fields);
    time->wYear = fields.Year;
    time->wMonth = fields.Month;
    time->wDay = fields.Day;
    time->wDayOfWeek = fields.Weekday;
    time->wHour = fields.Hour;
    time->wMinute = fields.Minute;
    time->wSecond = fields.Second;
    time->wMilliseconds = fields.Milliseconds;
    return TRUE;
}

BOOL __stdcall SystemTimeToFileTime(const SYSTEMTIME *time, FILETIME *file_time)
{
    TIME_FIELDS fields;
    LARGE_INTEGER value;

    fields.Year = time->wYear;
    fields.Month = time->wMonth;
    fields.Day = time->wDay;
    fields.Hour = time->wHour;
    fields.Minute = time->wMinute;
    fields.Second = time->wSecond;
    fields.Milliseconds = time->wMilliseconds;
    if (!RtlTimeFieldsToTime(&fields, &value)) {
        XapiSetLastNTError(STATUS_INVALID_PARAMETER);
        return FALSE;
    }
    file_time->dwLowDateTime = value.LowPart;
    file_time->dwHighDateTime = value.HighPart;
    return TRUE;
}

// the wDay of a cutover that falls on the last wDayOfWeek of its month
#define LAST_OCCURRENCE 5
#define DAYS_PER_WEEK 7

// convert cutover to *system_time. an explicit date must be valid and at least
// as late as current. without a year, wDay selects an occurrence of wDayOfWeek
// in the month. this_year uses the current year, otherwise choose the next
// occurrence on or after current. return FALSE for an invalid date
BOOLEAN RtlpCutoverTimeToSystemTime(SYSTEMTIME *cutover,
                                    LARGE_INTEGER *system_time,
                                    LARGE_INTEGER *current, BOOLEAN this_year)
{
    SYSTEMTIME now;

    FileTimeToSystemTime((FILETIME *)current, &now);
    if (cutover->wYear) {
        if (!SystemTimeToFileTime(cutover, (FILETIME *)system_time)) {
            return FALSE;
        }
        if (system_time->QuadPart < current->QuadPart) {
            return FALSE;
        }
        return TRUE;
    } else {
        TIME_FIELDS fields;
        TIME_FIELDS found;
        LARGE_INTEGER time;
        short day;
        short i;
        short occurrence;
        short year;
        short month;
        short weekday;
        BOOLEAN check_next_year;

        occurrence = cutover->wDay;
        if (occurrence > LAST_OCCURRENCE || occurrence == 0) {
            return FALSE;
        }
        weekday = cutover->wDayOfWeek;
        month = cutover->wMonth;
        check_next_year = FALSE;
        if (!this_year) {
            if (month < now.wMonth) {
                year = now.wYear + 1;
            } else if (month > now.wMonth) {
                year = now.wYear;
            } else {
                year = now.wYear;
                check_next_year = TRUE;
            }
        } else {
            year = now.wYear;
        }
    next_year:
        fields.Year = year;
        fields.Month = month;
        fields.Day = 1;
        fields.Hour = cutover->wHour;
        fields.Minute = cutover->wMinute;
        fields.Second = cutover->wSecond;
        fields.Milliseconds = cutover->wMilliseconds;
        fields.Weekday = 0;
        if (!RtlTimeFieldsToTime(&fields, &time)) {
            return FALSE;
        }
        // go to the first such weekday, then on by weeks to the wDay'th, or to
        // the month's last where it has fewer
        RtlTimeToTimeFields(&time, &found);
        if (found.Weekday > weekday) {
            fields.Day += DAYS_PER_WEEK - (found.Weekday - weekday);
        } else if (found.Weekday < weekday) {
            fields.Day += weekday - found.Weekday;
        }
        day = fields.Day;
        i = 1;
        while (i < occurrence) {
            fields.Day += DAYS_PER_WEEK;
            if (!RtlTimeFieldsToTime(&fields, &time)) {
                break;
            }
            RtlTimeToTimeFields(&time, &found);
            i++;
            day = found.Day;
        }
        fields.Day = day;
        if (!RtlTimeFieldsToTime(&fields, &time)) {
            return FALSE;
        }
        // this month's may have passed already
        if (check_next_year) {
            if (fields.Day < now.wDay) {
                check_next_year = FALSE;
                year++;
                goto next_year;
            }
            if (fields.Day == now.wDay) {
                if (time.QuadPart < current->QuadPart) {
                    check_next_year = FALSE;
                    year++;
                    goto next_year;
                }
            }
        }
        *system_time = time;
        return TRUE;
    }
}

// read the console's time zone, without its daylight time when the owner
// doesn't let it keep one. it returns the TIME_ZONE_ID_ of the time kept now:
// UNKNOWN for a zone without cutovers, or INVALID, with the last error set,
// when the settings can't be read
unsigned long GetTimeZoneInformation(TIME_ZONE_INFORMATION *zone)
{
    BOOL daylight_allowed;
    LARGE_INTEGER now;
    LARGE_INTEGER standard_cutover;
    LARGE_INTEGER daylight_cutover;
    LARGE_INTEGER bias;
    LARGE_INTEGER daylight_starts;
    LARGE_INTEGER standard_starts;
    unsigned long zone_id = TIME_ZONE_ID_UNKNOWN;
    unsigned long error =
        XapipQueryTimeZoneInformation(zone, &daylight_allowed);

    if (error) {
        SetLastError(error);
        return TIME_ZONE_ID_INVALID;
    }
    if (!daylight_allowed) {
        zone->StandardBias = 0;
        memset(&zone->StandardDate, 0, sizeof(zone->StandardDate));
        zone->DaylightBias = 0;
        memset(&zone->DaylightDate, 0, sizeof(zone->DaylightDate));
        memset(zone->DaylightName, 0, sizeof(zone->DaylightName));
    }
    KeQuerySystemTime(&now);
    if (zone->StandardDate.wMonth && zone->DaylightDate.wMonth &&
        RtlpCutoverTimeToSystemTime(&zone->StandardDate, &standard_cutover,
                                    &now, TRUE) &&
        RtlpCutoverTimeToSystemTime(&zone->DaylightDate, &daylight_cutover,
                                    &now, TRUE)) {
        // each cutover uses the local time in effect just before the change.
        // apply the outgoing period's bias to convert to UTC
        bias.QuadPart = (__int64)(zone->Bias * SECONDS_PER_MINUTE) *
                        FILETIME_UNITS_PER_SECOND;
        daylight_starts.QuadPart =
            (__int64)(zone->StandardBias * SECONDS_PER_MINUTE) *
                FILETIME_UNITS_PER_SECOND +
            bias.QuadPart + daylight_cutover.QuadPart;
        standard_starts.QuadPart =
            (__int64)(zone->DaylightBias * SECONDS_PER_MINUTE) *
                FILETIME_UNITS_PER_SECOND +
            bias.QuadPart + standard_cutover.QuadPart;
        if (daylight_starts.QuadPart < standard_starts.QuadPart) {
            if (now.QuadPart >= daylight_starts.QuadPart &&
                now.QuadPart < standard_starts.QuadPart) {
                zone_id = TIME_ZONE_ID_DAYLIGHT;
            } else {
                zone_id = TIME_ZONE_ID_STANDARD;
            }
        } else {
            if (now.QuadPart >= standard_starts.QuadPart &&
                now.QuadPart < daylight_starts.QuadPart) {
                zone_id = TIME_ZONE_ID_STANDARD;
            } else {
                zone_id = TIME_ZONE_ID_DAYLIGHT;
            }
        }
    }
    return zone_id;
}

// set *bias to what the console's local time is behind UTC now, in the units
// of KeQuerySystemTime. it is 0 when the zone can't be read
void XapipGetTimeZoneBias(LARGE_INTEGER *bias)
{
    TIME_ZONE_INFORMATION zone;
    long minutes;

    switch (GetTimeZoneInformation(&zone)) {
    case TIME_ZONE_ID_UNKNOWN:
        minutes = zone.Bias;
        break;
    case TIME_ZONE_ID_STANDARD:
        minutes = zone.Bias + zone.StandardBias;
        break;
    case TIME_ZONE_ID_DAYLIGHT:
        minutes = zone.Bias + zone.DaylightBias;
        break;
    default:
        minutes = 0;
        break;
    }
    bias->QuadPart =
        (__int64)(minutes * SECONDS_PER_MINUTE) * FILETIME_UNITS_PER_SECOND;
}

void __stdcall GetLocalTime(SYSTEMTIME *time)
{
    LARGE_INTEGER now;
    LARGE_INTEGER bias;
    LARGE_INTEGER local;
    TIME_FIELDS fields;

    KeQuerySystemTime(&now);
    XapipGetTimeZoneBias(&bias);
    local.QuadPart = now.QuadPart - bias.QuadPart;
    RtlTimeToTimeFields(&local, &fields);
    time->wYear = fields.Year;
    time->wMonth = fields.Month;
    time->wDayOfWeek = fields.Weekday;
    time->wDay = fields.Day;
    time->wHour = fields.Hour;
    time->wMinute = fields.Minute;
    time->wSecond = fields.Second;
    time->wMilliseconds = fields.Milliseconds;
}
