#include "prayer_schedule.h"

static uint32_t unpack(const uint8_t *bytes) {
    return bytes[0] | (uint32_t(bytes[1]) << 8) | (uint32_t(bytes[2]) << 16);
}

uint16_t DayTimings::localTime(PrayerName name) const {
    return unpack(prayers[name]) & 0x7ff;
}

int16_t DayTimings::utcOffset(PrayerName name) const {
    return int16_t(unpack(prayers[name]) >> 11) - 1024;
}

bool DayTimings::isValid() const {
    for (int index = FAJR; index < NONE; index++) {
        const auto name = static_cast<PrayerName>(index);
        if (localTime(name) >= MINUTES_PER_DAY || utcOffset(name) < -840 || utcOffset(name) > 840) {
            return false;
        }
    }
    return true;
}

void DayTimings::setLocalTime(PrayerName name, uint16_t minute) {
    prayers[name][0] = minute & 0xff;
    prayers[name][1] = minute >> 8;
    prayers[name][2] = 0x20; // Encoded UTC offset of zero for the legacy local clock
}

size_t PrayerSchedule::storedSize() const {
    return offsetof(PrayerSchedule, days) + dayCount * sizeof(DayTimings);
}

Prayer PrayerSchedule::nextPrayer(int64_t nowSeconds) const {
    Prayer next{0, 0, NONE};
    if (nowSeconds < MIN_CLOCK_SECONDS || dayCount == 0) {
        return next;
    }

    const int64_t nowMinute = nowSeconds / 60;
    const int64_t today = nowMinute / MINUTES_PER_DAY;
    const int64_t firstCandidate = today > firstDay ? today - firstDay - 1 : 0;
    const int64_t lastCandidate = today + 2 - firstDay;
    int64_t nextMinute = 0;
    // An offset can move a prayer onto the preceding or following UTC date.
    for (int64_t index = firstCandidate; index < dayCount && index <= lastCandidate; index++) {
        const auto &day = days[index];
        const int64_t midnightMinute = (firstDay + index) * MINUTES_PER_DAY;
        for (int prayerIndex = FAJR; prayerIndex < NONE; prayerIndex++) {
            const auto name = static_cast<PrayerName>(prayerIndex);
            const uint16_t localMinute = day.localTime(name);
            const int64_t prayerMinute = midnightMinute + localMinute - day.utcOffset(name);
            if (prayerMinute > nowMinute && (next.name == NONE || prayerMinute < nextMinute)) {
                nextMinute = prayerMinute;
                next = {uint8_t(localMinute / 60), uint8_t(localMinute % 60), name};
            }
        }
    }
    return next;
}

static bool isLeapYear(uint16_t year) {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

uint16_t calendarDay(uint16_t year, uint8_t month, uint8_t day) {
    constexpr uint8_t monthLengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 2020 || year > 2099 || month < 1 || month > 12 || day < 1 ||
        day > monthLengths[month - 1] + (month == 2 && isLeapYear(year))) {
        return 0;
    }

    uint16_t days = day - 1;
    for (uint16_t previousYear = 1970; previousYear < year; previousYear++) {
        days += 365 + isLeapYear(previousYear);
    }
    for (uint8_t previousMonth = 1; previousMonth < month; previousMonth++) {
        days += monthLengths[previousMonth - 1] + (previousMonth == 2 && isLeapYear(year));
    }
    return days;
}
