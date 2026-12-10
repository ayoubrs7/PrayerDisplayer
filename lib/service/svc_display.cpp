/*===========================================================================*/
/// \file svc_display.cpp
///
/// \brief
///    Module for handling data to be displayed on the screen
///
/// \details
///    Handle the data to be displayed on the screen and the logic for the display
///
/// \author
///    Ayoub Q.
///
/*===========================================================================*/

/*=============================================================================
                                     Includes
=============================================================================*/

#include "svc_display.h"
#include "Adafruit_SSD1306.h"
#include "Fonts/FreeSerif9pt7b.h"
#include <Wire.h>

/*=============================================================================
                                     Defines
=============================================================================*/

#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels

/*=============================================================================
                                     Macros
=============================================================================*/

/*=============================================================================
                                 Type definitions
=============================================================================*/

/*=============================================================================
                                    Structures
=============================================================================*/

/*=============================================================================
                            Private Function Prototypes
=============================================================================*/

String svcPrayerNameToString(PrayerName prayerName);

/*=============================================================================
                                Private Variables
=============================================================================*/

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

/*=============================================================================
                                Private Constants
=============================================================================*/

/*=============================================================================
                                Library Entry Point
=============================================================================*/

/*=============================================================================
                                Public Functions
=============================================================================*/

bool svcDisplayInit() {
    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
        return false;
    }
      display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    
    // Display title
    display.setFont(&FreeSerif9pt7b);
    int16_t x1, y1;
    uint16_t w, h;
    const char* title = "PrayerDisplayer";
    display.getTextBounds(title, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 15);
    display.println(title);
    
    // Get and display device ID (bytes in reverse order)
    uint64_t chipId = ESP.getEfuseMac();
    uint32_t id = (uint32_t)chipId;
    // Swap the byte order to get a different representation
    uint32_t swappedId = ((id & 0xFF) << 24) | 
                        ((id & 0xFF00) << 8) |
                        ((id & 0xFF0000) >> 8) |
                        ((id & 0xFF000000) >> 24);
    char idStr[9]; // 8 characters + null terminator
    snprintf(idStr, sizeof(idStr), "%08X", swappedId);
    
    // Display the instruction message
    display.setFont(NULL); // Use default font for message
    display.setTextSize(1);
    const char* message = "Look for this ID on";
    display.getTextBounds(message, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 32);
    display.println(message);
    
    // Display the second line of the message
    const char* message2 = "the Prayer App!";
    display.getTextBounds(message2, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 42);
    display.println(message2);
    
    // Display the ID 
    display.setTextSize(1);
    display.getTextBounds(idStr, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 55);
    display.println(idStr);
      display.display();
    
    // Longer delay to make sure the ID and message are visible to users
    delay(3500);
    
    return true;
}

void svcDisplaySetPowered(bool powered) {
    display.ssd1306_command(powered ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
}

void svcDisplayClockRequired() {
    display.clearDisplay();
    display.setFont(nullptr);
    display.setTextSize(1);
    display.setCursor(25, 20);
    display.println("Clock needs sync");
    display.setCursor(7, 32);
    display.println("Connect to this");
    display.setCursor(7, 44);
    display.println("displayer in the app.");
    display.display();
}

void svcDisplayNextPrayer(Prayer nextPrayer) {
    display.clearDisplay(); // Clear the display before drawing new content

    if (nextPrayer.name == NONE) {
        display.setFont(nullptr);
        display.setTextSize(1);
        display.setCursor(10, 20);
        display.println("No upcoming prayer");
        display.setCursor(7, 32);
        display.println("Update prayer times");
        display.setCursor(10, 44);
        display.println("in the Prayer App.");
        display.display();
        return;
    }

    // Display the header
    display.setTextSize(1);
    display.setFont(&FreeSerif9pt7b);
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds("Next Prayer:", 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 15);
    display.println("Next Prayer:");

    // Display the prayer name
    display.setTextSize(1); // Increase text size for better readability
    display.getTextBounds(svcPrayerNameToString(nextPrayer.name), 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 35); // Adjust cursor position
    display.println(svcPrayerNameToString(nextPrayer.name));

    // Display the prayer time
    display.setTextSize(1); // Keep the same text size for consistency
    char timeBuffer[6]; // Buffer to hold the formatted time string
    sprintf(timeBuffer, "%02d:%02d", nextPrayer.hour, nextPrayer.minute);
    display.getTextBounds(timeBuffer, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((SCREEN_WIDTH - w) / 2, 55); // Adjust cursor position
    display.println(timeBuffer);

    display.display(); // Update the display with the new content
}

/*=============================================================================
                                Private Functions
=============================================================================*/

String svcPrayerNameToString(PrayerName prayerName) {
    switch (prayerName) {
        case FAJR:
            return "Fajr";
        case DHUHR:
            return "Dhuhr";
        case ASR:
            return "Asr";
        case MAGHRIB:
            return "Maghrib";
        case ISHA:
            return "Isha";
        default:
            return "None";
    }
}
