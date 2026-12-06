// ReadMate Lite settings. This is the only file you need to edit.
#pragma once

// ---- 1. Main screen (TFT) ----------------------------------------------
#define TFT_ILI9341 1
#define TFT_ST7789 2
#define TFT_ST7735 3
#define TFT_GC9A01 4   // the round one
#define TFT_TYPE TFT_ST7789  // set for a 1.3 inch 240x240 screen

#define TFT_WIDTH_PX 240   // ST7789 only: panel size held upright
#define TFT_HEIGHT_PX 240  // ST7789 only: 240 for a square screen
#define TFT_ROTATE 2       // 0 to 3 turns the picture
#define TFT_INVERT -1      // colours look like a photo negative? try 1, then 0
#define ST7735_TAB INITR_BLACKTAB  // ST7735 only; edges wrong? try INITR_GREENTAB

// ---- 2. Small screen (OLED) --------------------------------------------
#define OLED_SH1106 1
#define OLED_SSD1306 2
#define OLED_TYPE OLED_SH1106  // usual for 1.3 inch
#define OLED_SPI 0             // 1 if it has 6 or 7 pins instead of 4
#define OLED_ADDRESS 0x3C      // 4-pin version only

// ---- 3. Buzzer ---------------------------------------------------------
#define BUZZER_PASSIVE 1  // 0 for an active buzzer (beeps when simply powered)
#define BUZZER_IDLE LOW   // HIGH for modules that sound on a LOW signal

// ---- 4. Wi-Fi ----------------------------------------------------------
#define HOTSPOT_PASSWORD "november08"    // <-- REQUIRED: choose 8 or more characters
#define HOME_WIFI_NAME "ReadMeLite"      // optional: leave empty to use only the hotspot
#define HOME_WIFI_PASSWORD ""  // 2.4 GHz networks only
