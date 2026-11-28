#pragma once

#include <Arduino.h>
#include "prayer_schedule.h"

_Noreturn void modBTETaskProcess(void *pvParameters);
bool modTimingsInit();
bool modTimingsDisplayShouldBeOff();
enum class PrayerStatus { NoSchedule, ClockRequired, ScheduleReady };
PrayerStatus modTimingsGetNextPrayer(Prayer &nextPrayer);
