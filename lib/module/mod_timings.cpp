/// Receives BLE prayer schedules and saves complete transfers to flash.
#include "mod_timings.h"
#include <BLEDevice.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <sys/time.h>

#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error Bluetooth is not enabled
#endif

static constexpr char SERVICE_UUID[] = "4fafc201-1fb5-459e-8fcc-c5c9c331914b";
static constexpr char CHARACTERISTIC_UUID[] = "beb5483e-36e1-4688-b7f5-ea07361b26a8";
static constexpr char DISPLAY_HOURS_UUID[] = "98cff149-3ba2-4f81-9169-7407b36e5193";
static constexpr char SCHEDULE_KEY[] = "schedule-v1";
static constexpr char DISPLAY_HOURS_KEY[] = "display-hours";

enum Packet : uint8_t {
    LEGACY_CLOCK = 0x20,
    LEGACY_DAY = 0x42,
    LEGACY_BEGIN = 0x69,
    LEGACY_COMMIT = 0x88,
    SCHEDULE_BEGIN = 0x70,
    SCHEDULE_DAY = 0x71,
    SCHEDULE_COMMIT = 0x72,
    CLOCK_SYNC = 0x73,
};

enum TransferStatus : uint8_t { IDLE, RECEIVING, SAVED, REJECTED, STORAGE_ERROR, CLOCK_REQUIRED };

static SemaphoreHandle_t scheduleMutex;
static Preferences preferences;
static bool storageReady;
static PrayerSchedule activeSchedule;
static PrayerSchedule incomingSchedule;
static uint16_t daysReceived;
static TransferStatus transferStatus;
static bool legacyTransfer;
static uint32_t legacyClock;
static uint32_t legacyClockMillis;
static uint32_t displayHours;

struct ClockOffset {
    uint32_t fromSeconds;
    int16_t minutes;
};

static ClockOffset displayOffsets[3];
static int64_t displayClockStarted;

static uint16_t readU16(const uint8_t *bytes) {
    return bytes[0] | (uint16_t(bytes[1]) << 8);
}

static uint32_t readU32(const uint8_t *bytes) {
    return readU16(bytes) | (uint32_t(readU16(bytes + 2)) << 16);
}

static bool validDisplayHours(uint16_t off, uint16_t on) {
    return (off == 0 && on == 0) || (off < MINUTES_PER_DAY && on < MINUTES_PER_DAY && off != on);
}

static constexpr bool insideOffWindow(uint16_t minute, uint16_t off, uint16_t on) {
    return off < on ? minute >= off && minute < on :
        off > on && (minute >= off || minute < on);
}

static_assert(insideOffWindow(1320, 1320, 360) && insideOffWindow(0, 1320, 360) &&
              !insideOffWindow(360, 1320, 360) && !insideOffWindow(1319, 1320, 360),
              "Overnight windows include the start and exclude the end");
static_assert(insideOffWindow(720, 600, 800) && !insideOffWindow(800, 600, 800) &&
              !insideOffWindow(0, 0, 0), "Daytime and disabled windows");

bool modTimingsInit() {
    scheduleMutex = xSemaphoreCreateMutex();
    storageReady = scheduleMutex && preferences.begin("prayer", false);
    if (!storageReady) {
        return false;
    }

    const uint32_t savedHours = preferences.getUInt(DISPLAY_HOURS_KEY, 0);
    if (validDisplayHours(uint16_t(savedHours), savedHours >> 16)) {
        displayHours = savedHours;
    }

    const size_t size = preferences.getBytesLength(SCHEDULE_KEY);
    if (size == 0) {
        return true;
    }
    if (size < offsetof(PrayerSchedule, days) || size > sizeof(activeSchedule) ||
        preferences.getBytes(SCHEDULE_KEY, &activeSchedule, size) != size ||
        activeSchedule.firstDay == 0 || activeSchedule.dayCount == 0 ||
        activeSchedule.dayCount > MAX_SCHEDULE_DAYS || activeSchedule.storedSize() != size) {
        activeSchedule.dayCount = 0;
        return false;
    }
    return true;
}

bool modTimingsDisplayShouldBeOff() {
    if (!scheduleMutex) {
        return false;
    }
    xSemaphoreTake(scheduleMutex, portMAX_DELAY);
    bool off = false;
    if (displayHours != 0 && displayOffsets[0].fromSeconds != 0) {
        const int64_t now = displayOffsets[0].fromSeconds +
            (esp_timer_get_time() - displayClockStarted) / 1000000;
        int16_t offset = displayOffsets[0].minutes;
        for (const auto &change : displayOffsets) {
            if (change.fromSeconds != 0 && change.fromSeconds <= now) {
                offset = change.minutes;
            }
        }
        const auto minute = (now / 60 + offset) % MINUTES_PER_DAY;
        off = insideOffWindow(minute, uint16_t(displayHours), displayHours >> 16);
    }
    xSemaphoreGive(scheduleMutex);
    return off;
}

static bool clockNeedsSync(int64_t now) {
    // Legacy transfers carry up to 31 days and use a local clock.
    return activeSchedule.dayCount > 31 && now < MIN_CLOCK_SECONDS;
}

PrayerStatus modTimingsGetNextPrayer(Prayer &nextPrayer) {
    if (!scheduleMutex) {
        return PrayerStatus::NoSchedule;
    }
    xSemaphoreTake(scheduleMutex, portMAX_DELAY);
    const auto now = time(nullptr);
    const auto status = activeSchedule.dayCount == 0 ? PrayerStatus::NoSchedule :
        clockNeedsSync(now) ? PrayerStatus::ClockRequired : PrayerStatus::ScheduleReady;
    nextPrayer = activeSchedule.nextPrayer(now);
    xSemaphoreGive(scheduleMutex);
    return status;
}

static bool beginTransfer(uint16_t dayCount, uint16_t firstDay, bool legacy) {
    if (dayCount == 0 || dayCount > MAX_SCHEDULE_DAYS || (!legacy && firstDay == 0)) {
        return false;
    }
    incomingSchedule.firstDay = firstDay;
    incomingSchedule.dayCount = dayCount;
    daysReceived = 0;
    legacyTransfer = legacy;
    transferStatus = RECEIVING;
    return true;
}

static bool addAnnualDay(const uint8_t *packet, size_t size) {
    if (transferStatus != RECEIVING || legacyTransfer || daysReceived >= incomingSchedule.dayCount ||
        size != 3 + sizeof(DayTimings) || readU16(packet + 1) != daysReceived) {
        return false;
    }
    DayTimings &day = incomingSchedule.days[daysReceived];
    memcpy(day.prayers, packet + 3, sizeof(day.prayers));
    if (!day.isValid()) {
        return false;
    }
    daysReceived++;
    return true;
}

static bool addLegacyDay(const uint8_t *packet, size_t size) {
    if (transferStatus != RECEIVING || !legacyTransfer || daysReceived >= incomingSchedule.dayCount ||
        size != 15) {
        return false;
    }
    const uint16_t date = calendarDay(packet[3] * 100 + packet[4], packet[2], packet[1]);
    if (date == 0) {
        return false;
    }
    if (daysReceived == 0) {
        incomingSchedule.firstDay = date;
    }
    if (date != incomingSchedule.firstDay + daysReceived) {
        return false;
    }
    DayTimings &day = incomingSchedule.days[daysReceived];
    for (int index = FAJR; index < NONE; index++) {
        const uint8_t hour = packet[5 + 2 * index];
        const uint8_t minute = packet[6 + 2 * index];
        if (hour >= 24 || minute >= 60) {
            return false;
        }
        day.setLocalTime(static_cast<PrayerName>(index), hour * 60 + minute);
    }
    daysReceived++;
    return true;
}

static bool stageLegacyClock(const uint8_t *packet, size_t size) {
    legacyClock = 0;
    if (size != 8 || packet[1] >= 24 || packet[2] >= 60 || packet[3] >= 60) {
        return false;
    }
    const uint16_t day = calendarDay(packet[6] * 100 + packet[7], packet[5], packet[4]);
    if (day == 0) {
        return false;
    }
    legacyClock = uint32_t(day) * 86400 + packet[1] * 3600 + packet[2] * 60 + packet[3];
    legacyClockMillis = millis();
    return true;
}

static void commitTransfer(uint32_t seconds, bool legacy) {
    const auto clockSeconds = static_cast<time_t>(seconds);
    const uint32_t clockDay = seconds / 86400;
    if (transferStatus != RECEIVING || legacyTransfer != legacy ||
        daysReceived != incomingSchedule.dayCount || seconds < MIN_CLOCK_SECONDS ||
        int64_t(clockSeconds) != seconds || (legacy && legacyClock == 0) ||
        incomingSchedule.firstDay > clockDay + 1 ||
        incomingSchedule.firstDay + uint32_t(incomingSchedule.dayCount) < clockDay) {
        transferStatus = REJECTED;
        return;
    }
    const size_t size = incomingSchedule.storedSize();
    if (!storageReady || preferences.putBytes(SCHEDULE_KEY, &incomingSchedule, size) != size) {
        transferStatus = STORAGE_ERROR;
        return;
    }

    xSemaphoreTake(scheduleMutex, portMAX_DELAY);
    memcpy(&activeSchedule, &incomingSchedule, size);
    timeval clock{clockSeconds, 0};
    settimeofday(&clock, nullptr);
    xSemaphoreGive(scheduleMutex);
    transferStatus = SAVED;
    Serial.printf("Saved %u days of prayer timings\n", daysReceived);
}

class ConnectionCallbacks : public BLEServerCallbacks {
    void onDisconnect(BLEServer *) override {
        transferStatus = IDLE;
        legacyClock = 0;
        BLEDevice::startAdvertising();
    }
};

class OperationCallbacks : public BLECharacteristicCallbacks {
    void onRead(BLECharacteristic *characteristic) override {
        auto status = transferStatus;
        if (status == IDLE && scheduleMutex) {
            xSemaphoreTake(scheduleMutex, portMAX_DELAY);
            if (clockNeedsSync(time(nullptr))) {
                status = CLOCK_REQUIRED;
            }
            xSemaphoreGive(scheduleMutex);
        }
        uint8_t response[] = {0x50, 0x44, 1, status};
        characteristic->setValue(response, sizeof(response));
    }

    void onWrite(BLECharacteristic *characteristic) override {
        const auto value = characteristic->getValue();
        if (value.empty()) {
            transferStatus = REJECTED;
            return;
        }

        const auto *packet = reinterpret_cast<const uint8_t *>(value.data());
        const size_t size = value.size();
        bool accepted = false;
        switch (packet[0]) {
            case SCHEDULE_BEGIN:
                accepted = size == 5 && beginTransfer(readU16(packet + 1), readU16(packet + 3), false);
                break;
            case SCHEDULE_DAY:
                accepted = addAnnualDay(packet, size);
                break;
            case SCHEDULE_COMMIT:
                if (size == 5) {
                    commitTransfer(readU32(packet + 1), false);
                    return;
                }
                break;
            case CLOCK_SYNC:
                if (size == 5 && transferStatus == IDLE && scheduleMutex) {
                    const uint32_t seconds = readU32(packet + 1);
                    const auto clockSeconds = static_cast<time_t>(seconds);
                    if (seconds >= MIN_CLOCK_SECONDS && int64_t(clockSeconds) == seconds) {
                        xSemaphoreTake(scheduleMutex, portMAX_DELAY);
                        if (clockNeedsSync(time(nullptr))) {
                            timeval clock{clockSeconds, 0};
                            settimeofday(&clock, nullptr);
                        }
                        xSemaphoreGive(scheduleMutex);
                    }
                }
                return;
            case LEGACY_CLOCK:
                accepted = stageLegacyClock(packet, size);
                break;
            case LEGACY_BEGIN:
                accepted = size == 2 && packet[1] <= 31 && beginTransfer(packet[1], 0, true);
                break;
            case LEGACY_DAY:
                accepted = addLegacyDay(packet, size);
                break;
            case LEGACY_COMMIT:
                if (size == 1) {
                    commitTransfer(legacyClock + uint32_t(millis() - legacyClockMillis) / 1000, true);
                    return;
                }
                break;
        }
        if (!accepted) {
            transferStatus = REJECTED;
        }
    }
};

class DisplayHoursCallbacks : public BLECharacteristicCallbacks {
    enum Status : uint8_t { OK, INVALID, FLASH_ERROR };
    Status status = OK;

    void onRead(BLECharacteristic *characteristic) override {
        uint8_t response[] = {status, uint8_t(displayHours), uint8_t(displayHours >> 8),
                              uint8_t(displayHours >> 16), uint8_t(displayHours >> 24)};
        characteristic->setValue(response, sizeof(response));
    }

    void onWrite(BLECharacteristic *characteristic) override {
        const auto value = characteristic->getValue();
        const auto *packet = reinterpret_cast<const uint8_t *>(value.data());
        status = INVALID;
        if (value.size() == 5 && packet[0] == 1) {
            if (!validDisplayHours(readU16(packet + 1), readU16(packet + 3))) {
                return;
            }
            const uint32_t hours = readU32(packet + 1);
            if (!storageReady ||
                (hours != displayHours && preferences.putUInt(DISPLAY_HOURS_KEY, hours) != sizeof(hours))) {
                status = FLASH_ERROR;
                return;
            }
            xSemaphoreTake(scheduleMutex, portMAX_DELAY);
            displayHours = hours;
            xSemaphoreGive(scheduleMutex);
            status = OK;
        } else if (value.size() == 19 && packet[0] == 2 && scheduleMutex) {
            ClockOffset offsets[3];
            for (size_t i = 0; i < 3; i++) {
                const auto *field = packet + 1 + 6 * i;
                offsets[i] = {readU32(field), int16_t(readU16(field + 4))};
                if (offsets[i].minutes < -840 || offsets[i].minutes > 840 ||
                    (i == 0 && offsets[i].fromSeconds < MIN_CLOCK_SECONDS) ||
                    (i > 0 && offsets[i].fromSeconds != 0 &&
                     (offsets[i - 1].fromSeconds == 0 ||
                      offsets[i].fromSeconds <= offsets[i - 1].fromSeconds))) {
                    return;
                }
            }
            xSemaphoreTake(scheduleMutex, portMAX_DELAY);
            memcpy(displayOffsets, offsets, sizeof(displayOffsets));
            // Legacy prayer packets can set a local clock, so track this clock independently.
            displayClockStarted = esp_timer_get_time();
            xSemaphoreGive(scheduleMutex);
            status = OK;
        }
    }
};

_Noreturn void modBTETaskProcess(void *) {
    BLEDevice::init("PrayerDisplayer");
    BLEServer *server = BLEDevice::createServer();
    BLEService *service = server->createService(SERVICE_UUID);
    BLECharacteristic *characteristic = service->createCharacteristic(
        CHARACTERISTIC_UUID, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE);
    server->setCallbacks(new ConnectionCallbacks());
    characteristic->setCallbacks(new OperationCallbacks());
    auto *displayHoursCharacteristic = service->createCharacteristic(
        DISPLAY_HOURS_UUID, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE);
    displayHoursCharacteristic->setCallbacks(new DisplayHoursCallbacks());
    service->start();

    BLEAdvertising *advertising = server->getAdvertising();
    advertising->addServiceUUID(SERVICE_UUID);
    advertising->setScanResponse(true);
    advertising->setMinPreferred(0x06);
    advertising->setMinPreferred(0x12);
    BLEDevice::startAdvertising();

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
