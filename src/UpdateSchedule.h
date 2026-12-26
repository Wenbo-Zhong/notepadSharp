#pragma once
#include <cstdint>

// Notepad++ noUpdate / autoUpdateMode values. The caller supplies today's
// local date as YYYYMMDD so scheduling never depends on a clock or time zone.
namespace UpdateSchedule {
inline constexpr int Disabled = 0, Startup = 1, Exit = 2;
inline constexpr int DefaultIntervalDays = 15;

namespace detail {
constexpr int monthDays(int year,int month) noexcept {
    constexpr int lengths[] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap = year%4 == 0 && (year%100 != 0 || year%400 == 0);
    return lengths[month]+(month == 2 && leap);
}
}

constexpr bool validDate(int date) noexcept {
    if (date < 10101 || date > 99991231) return false;
    const int year = date/10000, month = date/100%100, day = date%100;
    return month >= 1 && month <= 12 && day >= 1 && day <= detail::monthDays(year,month);
}

constexpr bool due(int mode,int phase,int nextDate,int today) noexcept {
    return (mode == Startup || mode == Exit) && mode == phase && validDate(today) &&
        (!validDate(nextDate) || today >= nextDate);
}

constexpr int nextDate(int today,int intervalDays) noexcept {
    if (!validDate(today)) return 0;
    int year = today/10000, month = today/100%100;
    // Match the updater's absolute interval, including INT_MIN and zero.
    // Count civil days so a daylight-saving transition cannot shift the date.
    const std::int64_t days = intervalDays < 0 ? -std::int64_t(intervalDays) : intervalDays;
    // Every 400 Gregorian years repeat exactly, including the leap days.
    const auto years = days/146097*400;
    if (years > 9999-year) return 99991231;
    year += static_cast<int>(years);
    int day = today%100+static_cast<int>(days%146097);
    for (;;) {
        const int length = detail::monthDays(year,month);
        if (day <= length) return year*10000+month*100+day;
        day -= length;
        if (++month > 12) {
            month = 1;
            if (++year > 9999) return 99991231;
        }
    }
}
}
