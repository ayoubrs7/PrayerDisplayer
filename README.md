# Prayer Displayer
The Prayer Displayer is a simple program that keeps track of your prayers and displays the next prayer depending on the time of the day.
To get the prayers timings, it uses a simple mobile app (still in development) that sends the timings to the device via BLE. 
The app itself is a simple Flutter app that makes a request to an API to get the timings and then sends them to the device via BLE which then process them to determine the next prayer. 

The firmware saves up to 366 consecutive days of prayer times in ESP32 flash. The app can replace the schedule at any time. After the final scheduled prayer, the display prompts for an update. After a complete power loss, connect in the app to restore the clock for a saved yearly schedule. This works offline. For a monthly schedule, use **Send prayer times** to restore the clock.

## Bluetooth schedule sync

Use service UUID `4fafc201-1fb5-459e-8fcc-c5c9c331914b` and characteristic UUID `beb5483e-36e1-4688-b7f5-ea07361b26a8`. Read the characteristic first. The response `[0x50, 0x44, 0x01, status]` identifies the annual protocol. Older firmware supports the existing monthly flow.

Write each packet in sequence with response. All multi-byte values are unsigned and little-endian.

1. Begin with `[0x70, dayCount:u16, firstDay:u16]`. The count is 1–366. Compute `firstDay` as the number of whole days since 1970-01-01 for the schedule's first **local calendar date**, treating that date as UTC midnight for the calculation.
2. Send one packet per day as `[0x71, dayIndex:u16, Fajr:u24, Dhuhr:u24, Asr:u24, Maghrib:u24, Isha:u24]`. Indexes start at zero and must be consecutive. Encode each prayer as `((utcOffsetMinutes + 1024) << 11) | localMinuteOfDay`. The offset is local time minus UTC at that prayer in the schedule's timezone. For example, 05:30 at UTC−05:00 encodes as bytes `[0x4A, 0xA1, 0x16]`. The per-prayer offset keeps the schedule correct across daylight saving changes.
3. Commit with `[0x72, currentUtcUnixSeconds:u32]`, using the current time at the end of the transfer. Read the same characteristic and confirm status `0x02` before reporting success.

Status values are `0x00` idle, `0x01` receiving, `0x02` saved, `0x03` rejected, and `0x04` flash write failure. A new begin packet allows a transfer to be retried from day zero. Incomplete transfers leave the previous saved schedule in use.

When idle with a saved schedule longer than 31 days and an unset clock, the characteristic reports status `0x05`. Write `[0x73, currentUtcUnixSeconds:u32]` to restore the clock. Read back `0x00` to confirm. This write only sets the clock and requires no flash write.

## Screen-off hours

The app can save a daily screen-off window, including overnight windows. The ESP32 saves the hours in flash and applies them using the phone's local time. Reconnect after a restart to restore the screen clock. Each connection also refreshes the next two timezone offset changes within the upcoming year.

Use characteristic `98cff149-3ba2-4f81-9169-7407b36e5193` on the same service. Read `[status:u8, offMinute:u16, onMinute:u16]`. Status values are 0 for success, 1 for invalid input, and 2 for flash write failure. All fields wider than a byte are little-endian.

- Write `[1, offMinute:u16, onMinute:u16]` to save a window. Minutes range from 0 through 1439. The off time is inclusive and the on time is exclusive. Use two zeroes to disable the window.
- Write `[2, now:u32, offset:i16, firstChange:u32, firstOffset:i16, secondChange:u32, secondOffset:i16]` to sync the screen clock. Times use UTC Unix seconds and offsets use signed minutes east of UTC. Fill unused transition fields with zeroes.

## Hardware
- ESP32 device (esp32dev)
- Small OLED display
  - We are using a 128x64 SSD1306 OLED display

