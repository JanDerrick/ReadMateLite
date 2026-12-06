# ReadMate Lite

A reading timer and book tracker: ESP32, two screens, two buttons, a buzzer and a
phone page.

**Status:** tested on a computer with stand-in hardware. **Not yet compiled for the
ESP32 or tried on a real board.**

## What is in and what is out

| Kept | Removed from the full version |
|---|---|
| Up to 10 books with page progress | Temperature, humidity and light sensors, LED |
| Reading timer with pause and time-up beep | Journal, quotes, vocabulary, bookmarks |
| Daily minutes goal and streak | Charts, history, estimates, reminders |
| Main screen: book and progress | Backup and restore, on-screen menus |
| Small screen: timer and Wi-Fi | Changing Wi-Fi from the phone |
| Phone page | |

## Parts

ESP32 DevKit V1, SPI TFT, 1.3 inch OLED, 2 push buttons, 1 buzzer (a 3-pin buzzer
module is easiest), breadboard, jumper wires, USB **data** cable.

## Plan: about 9 hours

These are estimates, not measured times. They assume you have all the parts.

| Step | Hours |
|---|---:|
| 1. Install the software | 1 |
| 2. Wire the small screen, first upload | 1.5 |
| 3. Wire the main screen, get a good picture | 2 |
| 4. Buttons and buzzer | 1 |
| 5. Phone page and the checklist | 1 |
| 6. Simple box or stand | 1 |
| Spare for problems | 1.5 |

## Wiring

Unplug USB while wiring. Signals are 3.3 V only.

| Part pin | ESP32 pin |
|---|---|
| **TFT** (1.3 inch ST7789) VCC | 3V3 |
| TFT GND | GND |
| TFT SCK / SCL | GPIO18 (D18) |
| TFT MOSI / SDA | GPIO23 (D23) |
| TFT CS | GPIO4 (D4). Many 1.3 inch modules have no CS pin: skip this wire |
| TFT DC / RS / A0 | GPIO27 (D27) |
| TFT RESET | GPIO33 (D33) |
| TFT BL / BLK / LED | 3V3 |
| **OLED** with 4 pins: VCC, GND | 3V3, GND |
| OLED SDA, SCL | GPIO21, GPIO22 |
| **Button A** | between GPIO17 (TX2) and GND |
| **Button B** | between GPIO32 (D32) and GND |
| **Buzzer module** VCC, GND, I/O | 3V3, GND, GPIO14 (D14) |

OLED with 6 or 7 pins (SPI): D0 to GPIO21, D1 to GPIO22, DC to GPIO16, RES to GPIO5,
CS (if present) to GND, and set `OLED_SPI 1`.

A bare buzzer needs a transistor: GPIO14 through 1 kΩ to the base of a BC547 or 2N2222,
emitter to GND, buzzer between 3V3 (+) and the collector. For a magnetic buzzer add a
1N4148 diode across it, stripe towards 3V3.

## Software

1. Install **Arduino IDE 2**.
2. File > Preferences > Additional boards manager URLs:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. Boards Manager: **esp32 by Espressif Systems, 3.3.13** (not 4.0.0).
4. Library Manager (choose "Install all" if asked about dependencies):
   - **U8g2**
   - **Adafruit GFX Library**
   - **Adafruit ST7735 and ST7789 Library**

## Settings

Open `ReadMateLite.ino` (keep the folder name), then edit `config.h`:

- Main screen: already set for a 1.3 inch 240x240 ST7789. `TFT_ROTATE` (0 to 3) turns
  the picture.
- `HOTSPOT_PASSWORD`: **required**, 8 or more characters.
- `OLED_TYPE`: leave as SH1106; try SSD1306 if the picture is shifted.
- `BUZZER_PASSIVE`: 0 for an active buzzer.
- `HOME_WIFI_NAME`, `HOME_WIFI_PASSWORD`: optional.

Choose board **ESP32 Dev Module**, select the port and press Upload. If it stops at
"Connecting...", hold the BOOT button. Open the Serial Monitor at **115200**.

For step 2, the main screen need not be connected.

## Using it

1. On your phone, join the Wi-Fi network **ReadMate** with your password. Stay connected
   if the phone says there is no internet.
2. Open `http://192.168.4.1`. This also gives ReadMate today's date.
3. Add a book.

With home Wi-Fi set, join your own network and open the address shown on the small
screen, or `http://readmate.local`.

| Button | Press | Hold (about 1 second) |
|---|---|---|
| A | Start, pause, resume | Finish and save |
| B, no session | Timer length: 15, 25, 45, 60, no limit | Next book |
| B, during a session | | Hold twice to discard |

Hold **B** while powering on to force the hotspot if home Wi-Fi gives trouble.

## Checklist

| Check | Pass looks like | OK? |
|---|---|---|
| Start-up | One beep; both screens show text | |
| Buttons | Serial Monitor prints one line per press | |
| Phone page | Opens and shows "Ready" | |
| Add a book | It appears on the main screen | |
| Wrong page (above the total) | Refused | |
| 1 minute timer (set in Settings) | Beeps at 0:00 and pauses | |
| Pause for a minute | Time does not move | |
| Goal 1 minute, then finish | "Today 1/1 min", streak 1 | |
| Unplug and plug in | Books and settings remain | |

## Troubleshooting

| Problem | Try |
|---|---|
| Compile error asking for the password | Fill it in |
| Any other compile error | Send the **first** error message |
| "Sketch too big" | Tools > Partition Scheme > Huge APP |
| Main screen white or blank | Check SCL, SDA, DC, RES and BLK wires |
| Picture sideways | `TFT_ROTATE` 0 to 3 |
| Colours like a negative | `TFT_INVERT` 1, then 0 |
| Small screen blank | VCC/GND order; `OLED_ADDRESS` 0x3D; wiring |
| No sound or constant sound | `BUZZER_PASSIVE`, `BUZZER_IDLE` |

## Good to know

- ReadMate has no clock. After a restart, open the phone page once so it knows the date.
- A session that is still open when the power goes is lost. Finished ones are saved.
- A session counts on the day you finish it.
- The main screen shows plain letters (ñ appears as n). The phone shows them correctly.
- No login or encryption: use it only on your own network.
- `config.h` holds your Wi-Fi password as plain text. Remove it before sharing the file.
