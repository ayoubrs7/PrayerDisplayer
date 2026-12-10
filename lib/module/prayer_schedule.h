#pragma once

#include <stddef.h>
#include <stdint.h>

enum PrayerName { FAJR, DHUHR, ASR, MAGHRIB, ISHA, NONE };

struct Prayer {
    uint8_t hour;
    uint8_t minute;
    PrayerName name;
};

constexpr uint16_t MAX_SCHEDULE_DAYS = 366;
constexpr int32_t MINUTES_PER_DAY = 1440;
constexpr uint32_t MIN_CLOCK_SECONDS = 1577836800; // 2020-01-01

struct DayTimings {
    uint8_t prayers[NONE][3];

    bool isValid() const;
    void setLocalTime(PrayerName name, uint16_t minute);
    uint16_t localTime(PrayerName name) const;
    int16_t utcOffset(PrayerName name) const;
};

struct PrayerSchedule {
    uint16_t firstDay; // Local calendar date expressed as days since 1970-01-01
    uint16_t dayCount;
    DayTimings days[MAX_SCHEDULE_DAYS];

    size_t storedSize() const;
    Prayer nextPrayer(int64_t nowSeconds) const;
};

uint16_t calendarDay(uint16_t year, uint8_t month, uint8_t day);
