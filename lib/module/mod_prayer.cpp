/*===========================================================================*/
/// \file mod_prayer.cpp
///
/// \brief
///    Module for managing the prayer timings
///
/// \details
///    Handle the prayer timings and the logic for the prayer times
///
/// \author
///    Ayoub Q.
///
/*===========================================================================*/

/*=============================================================================
                                     Includes
=============================================================================*/

#include <mod_prayer.h>
#include <mod_timings.h>
#include <svc_display.h>
#include <svc_cli.h>

/*=============================================================================
                                     Defines
=============================================================================*/

/*=============================================================================
                                     Macros
=============================================================================*/

/*=============================================================================
                                 Type definitions
=============================================================================*/

/*=============================================================================
                                      Enums
=============================================================================*/

typedef enum {
    MIN_DAY = 1,
    MIN_HOUR = 0,
    MIN_MINUTE = 0,
    MAX_DAY = 31,
    MAX_HOUR = 23,
    MAX_MINUTE = 59
} TimeLimits;

/*=============================================================================
                                    Structures
=============================================================================*/

/*=============================================================================
                            Private Function Prototypes
=============================================================================*/

static void setCurrentTime(cmd *c);

static void printCurrentTime(cmd *c);

static void modPrayerRegisterCommands();

static bool isTimeValid(tm time);

/*=============================================================================
                                Private Variables
=============================================================================*/

/*=============================================================================
                                Private Constants
=============================================================================*/

/*=============================================================================
                                Library Entry Point
=============================================================================*/

/*=============================================================================
                                Public Functions
=============================================================================*/

_Noreturn void modPrayerTaskProcess(void *) {
    modPrayerRegisterCommands();

    auto displayedStatus = PrayerStatus::NoSchedule;
    Prayer displayed{0, 0, NONE};
    bool displayOff = false;
    while (true) {
        const bool shouldBeOff = modTimingsDisplayShouldBeOff();
        if (shouldBeOff && !displayOff) {
            svcDisplaySetPowered(false);
        }
        Prayer next;
        const auto status = modTimingsGetNextPrayer(next);
        if (status == PrayerStatus::ClockRequired && status != displayedStatus) {
            svcDisplayClockRequired();
        }
        if (status == PrayerStatus::ScheduleReady &&
            (status != displayedStatus || next.name != displayed.name || next.hour != displayed.hour ||
             next.minute != displayed.minute)) {
            svcDisplayNextPrayer(next);
            displayed = next;
        }
        displayedStatus = status;
        if (!shouldBeOff && displayOff) {
            svcDisplaySetPowered(true);
        }
        displayOff = shouldBeOff;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/*=============================================================================
                                Private Functions
=============================================================================*/

void setCurrentTime(cmd *c) {
    Command cmd(c);
    if (cmd.countArgs() != 3) {
        Serial.println("Usage: settime <day> <hour> <minute>");
        return;
    }
    tm currentTime;
    time_t now;
    time(&now);
    localtime_r(&now, &currentTime);

    currentTime.tm_mday = cmd.getArgument(0).getValue().toInt();
    currentTime.tm_hour = cmd.getArgument(1).getValue().toInt();
    currentTime.tm_min = cmd.getArgument(2).getValue().toInt();
    if (!isTimeValid(currentTime)) {
        Serial.println("Invalid time");
        return;
    }


    time_t newTime = mktime(&currentTime);
    Serial.printf("Setting time to %02d:%02d\n", currentTime.tm_hour, currentTime.tm_min);
    struct timeval tv = {newTime, 0};
    settimeofday(&tv, nullptr);
}

void printCurrentTime(cmd *c) {
    tm currentTime;
    time_t now;
    time(&now);
    localtime_r(&now, &currentTime);
    Serial.printf("Current time is %02d:%02d\n", currentTime.tm_hour, currentTime.tm_min);
}

void modPrayerRegisterCommands() {
    SimpleCLI *cli = svcCliGetCli0();
    svcCliAddCmdHelp("settime", "Set the current time <day> <hour> <minute>");
    cli->addBoundlessCommand("settime", setCurrentTime);

    svcCliAddCmdHelp("gettime", "Get the current time");
    cli->addCommand("gettime", printCurrentTime);
}

bool isTimeValid(tm time) {
    return time.tm_mday >= MIN_DAY && time.tm_mday <= MAX_DAY &&
           time.tm_hour >= MIN_HOUR && time.tm_hour <= MAX_HOUR &&
           time.tm_min >= MIN_MINUTE && time.tm_min <= MAX_MINUTE;
}
