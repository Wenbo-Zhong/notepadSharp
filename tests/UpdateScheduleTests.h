#pragma once
#include "UpdateSchedule.h"
#include <climits>

inline void runUpdateScheduleTests() {
    using namespace UpdateSchedule;
    constexpr int today = 20240229;
    require(!due(Disabled,Disabled,0,today) && !due(Disabled,Startup,0,today) &&
        !due(Disabled,Exit,0,today) && !due(3,3,0,today),"disabled or unknown update modes never run");
    require(due(Startup,Startup,0,today) && !due(Startup,Exit,0,today) &&
        due(Exit,Exit,0,today) && !due(Exit,Startup,0,today),"first update runs only at its selected phase");
    require(due(Exit,Exit,20240228,today) && due(Exit,Exit,today,today) &&
        !due(Exit,Exit,20240301,today),"update becomes due on the scheduled day");
    require(validDate(20000229) && !validDate(19000229) && !validDate(20240431) &&
        !validDate(20241301) && !validDate(20240020) && !validDate(20241200) &&
        !validDate(0) && !validDate(INT_MIN) && !validDate(INT_MAX),"validate Gregorian dates before arithmetic");
    require(due(Startup,Startup,20250229,today) && !due(Startup,Startup,0,20250229) &&
        nextDate(20250229,1) == 0,"invalid deadline is due but an invalid clock cannot schedule a check");
    require(nextDate(today,0) == today && nextDate(today,1) == 20240301 &&
        nextDate(20241225,DefaultIntervalDays) == 20250109 && nextDate(20241225,-15) == 20250109,
        "zero, default and negative intervals respect month and year boundaries");
    require(nextDate(19991231,60) == 20000229 && nextDate(20991231,60) == 21000301 &&
        nextDate(today,365) == 20250228 && nextDate(today,146097) == 24240229,
        "century years and full Gregorian cycles count civil days");
    require(nextDate(20240310,1) == 20240311 && nextDate(20241103,1) == 20241104,
        "clock changes cannot skip or repeat a calendar day");
    require(nextDate(today,INT_MIN) == 99991231 && nextDate(today,INT_MAX) == 99991231 &&
        nextDate(99991231,1) == 99991231 && nextDate(99991230,1) == 99991231,
        "extreme intervals saturate at the final representable date");
}
