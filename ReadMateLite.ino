// ReadMate Lite: reading timer and book tracker with two screens and a phone page.
// 1. Edit config.h   2. Upload (board "ESP32 Dev Module")   See README.md.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <SPI.h>
#include <U8g2lib.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_timer.h>

#include "config.h"
#include "logic.h"
#include "page.h"

#if !defined(ESP_ARDUINO_VERSION) || ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(3, 3, 8)
#error "Install 'esp32 by Espressif Systems' 3.3.13 in the Boards Manager."
#endif
static_assert(sizeof(HOTSPOT_PASSWORD) >= 9 && sizeof(HOTSPOT_PASSWORD) <= 64,
              "config.h: choose a HOTSPOT_PASSWORD of 8 to 63 characters.");

// ---- pins (TFT SCK = 18 and MOSI = 23 are the ESP32's own SPI pins) ----
constexpr int PIN_TFT_CS = 4, PIN_TFT_DC = 27, PIN_TFT_RST = 33;
constexpr int PIN_OLED_A = 21, PIN_OLED_B = 22;     // 4-pin: SDA, SCL. SPI: CLK, MOSI
constexpr int PIN_OLED_DC = 16, PIN_OLED_RST = 5;   // SPI version only
constexpr int PIN_BUTTON_A = 17, PIN_BUTTON_B = 32;
constexpr int PIN_BUZZER = 14;

#if TFT_TYPE == TFT_ILI9341
#include <Adafruit_ILI9341.h>
Adafruit_ILI9341 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
#elif TFT_TYPE == TFT_ST7789
#include <Adafruit_ST7789.h>
Adafruit_ST7789 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
#elif TFT_TYPE == TFT_ST7735
#include <Adafruit_ST7735.h>
Adafruit_ST7735 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
#elif TFT_TYPE == TFT_GC9A01
#include <Adafruit_GC9A01A.h>
Adafruit_GC9A01A tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
#else
#error "config.h: set TFT_TYPE to TFT_ILI9341, TFT_ST7789, TFT_ST7735 or TFT_GC9A01."
#endif

#if OLED_SPI
#if OLED_TYPE == OLED_SH1106
U8G2_SH1106_128X64_NONAME_F_4W_SW_SPI oled(U8G2_R0, PIN_OLED_A, PIN_OLED_B, U8X8_PIN_NONE, PIN_OLED_DC, PIN_OLED_RST);
#else
U8G2_SSD1306_128X64_NONAME_F_4W_SW_SPI oled(U8G2_R0, PIN_OLED_A, PIN_OLED_B, U8X8_PIN_NONE, PIN_OLED_DC, PIN_OLED_RST);
#endif
#else
#if OLED_TYPE == OLED_SH1106
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_B, PIN_OLED_A);
#else
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_B, PIN_OLED_A);
#endif
#endif

constexpr uint16_t kBack = 0x18C3, kText = 0xF73A, kAccent = 0xDD28, kSoft = 0x946F;  // colours

rm::Tracker app;
Preferences store;
WebServer server(80);
rm::Button buttonA, buttonB;

int64_t clockOffsetSec = 0;  // phone's local time minus uptime; 0 = date unknown
String networkName, address;
const char *message = "";
uint32_t messageMs = 0, discardAskedMs = 0, beepMs = 0, oledMs = 0, shownDay = 0;
bool discardAsked = false, tftStale = true, beepOn = false;
int beepsLeft = 0;

uint64_t nowMs() { return esp_timer_get_time() / 1000; }  // never wraps around

uint32_t today() {  // local day number, 0 while unknown
  if (!clockOffsetSec) return 0;
  return static_cast<uint32_t>((clockOffsetSec + static_cast<int64_t>(nowMs() / 1000)) / 86400);
}

void save() {
  if (store.putBytes("data", &app.data, sizeof(app.data)) != sizeof(app.data)) Serial.println("Saving failed.");
  tftStale = true;
}

void load() {
  store.begin("rmlite", false);
  if (store.getBytesLength("data") != sizeof(app.data) ||
      store.getBytes("data", &app.data, sizeof(app.data)) != sizeof(app.data) || !app.valid()) {
    app.reset();
    Serial.println("Starting with an empty shelf.");
  }
}

// ---- buzzer (never blocks) ----
void sound(bool on) {
#if BUZZER_PASSIVE
  if (on) {
    ledcAttach(PIN_BUZZER, 2200, 10);
    ledcWrite(PIN_BUZZER, 512);
  } else {
    ledcDetach(PIN_BUZZER);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, BUZZER_IDLE);
  }
#else
  digitalWrite(PIN_BUZZER, on ? !BUZZER_IDLE : BUZZER_IDLE);
#endif
}

void beep(int times) { beepsLeft = times; }

void updateBuzzer() {
  if (millis() - beepMs < 100) return;
  if (beepOn) {
    sound(false);
    beepOn = false;
    beepMs = millis();
  } else if (beepsLeft > 0) {
    --beepsLeft;
    sound(true);
    beepOn = true;
    beepMs = millis();
  }
}

// ---- actions shared by the buttons and the phone ----
void say(const char *text) {
  message = text;
  messageMs = millis();
}

void doToggle() {
  app.toggle(nowMs());
  say(app.state == rm::State::Running ? "Enjoy your book" : "Paused");
  beep(1);
}

void doFinish() {
  if (app.state == rm::State::Idle) return;
  discardAsked = false;
  const bool goal = app.finish(nowMs(), today());
  save();
  say(goal ? "Daily goal reached!" : "Saved. Update page.");
  beep(goal ? 3 : 2);
}

void doDiscard() {
  discardAsked = false;
  app.cancel();
  say("Session discarded");
}

void handleButtons() {
  const rm::Press a = buttonA.update(digitalRead(PIN_BUTTON_A) == LOW, millis());
  const rm::Press b = buttonB.update(digitalRead(PIN_BUTTON_B) == LOW, millis());
  if (a != rm::Press::None) Serial.println(a == rm::Press::Short ? "Button A" : "Button A (held)");
  if (b != rm::Press::None) Serial.println(b == rm::Press::Short ? "Button B" : "Button B (held)");

  if (a == rm::Press::Short) doToggle();
  if (a == rm::Press::Long) doFinish();

  const bool idle = app.state == rm::State::Idle;
  if (b == rm::Press::Short) {
    if (idle) {
      app.nextTimer();
      save();
      say("Timer changed");
    } else {
      say("Hold B to discard");
    }
  }
  if (b == rm::Press::Long) {
    if (idle) {
      app.nextBook();
      save();
      say("Next book");
    } else if (discardAsked && millis() - discardAskedMs < 4000) {
      discardAsked = false;
      doDiscard();
    } else {  // ask first: discarding cannot be undone
      discardAsked = true;
      discardAskedMs = millis();
      say("Hold B again: discard");
    }
  }
}

// ---- screens ----
void tftLine(const char *text, int y, int size, uint16_t colour) {
  tft.setTextSize(size);
  tft.setTextColor(colour);
  tft.setCursor((tft.width() - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  tft.print(text);
}

// The big screen shows the book and your progress. It redraws only on changes.
void drawTft() {
  const int w = tft.width(), h = tft.height();
  const int size = w >= 200 ? 2 : 1;
  const int usable = TFT_TYPE == TFT_GC9A01 ? w * 65 / 100 : w - 8;  // round: keep off the edge
  const int fits = usable / (6 * size);
  char line[80];
  tft.fillScreen(kBack);

  if (app.data.count == 0) {
    tftLine("No books yet", h * 35 / 100, size, kText);
    tftLine("Add one on your phone", h * 50 / 100, 1, kSoft);
  } else {
    const rm::Book &book = app.data.books[app.data.current];
    char title[rm::kTitleBytes + 1], author[rm::kAuthorBytes + 1];
    rm::plainText(book.title, title, sizeof(title));
    rm::plainText(book.author, author, sizeof(author));
    const char *rest = title;
    for (int row = 0; row < 2 && *rest; ++row) {  // title on up to two lines
      int length = strlen(rest);
      if (length > fits) {
        length = fits;
        for (int i = fits; i > fits / 2; --i) {
          if (rest[i] == ' ') {
            length = i;
            break;
          }
        }
      }
      snprintf(line, sizeof(line), "%.*s", length, rest);
      tftLine(line, h * 13 / 100 + row * 10 * size, size, kText);
      rest += length;
      while (*rest == ' ') ++rest;
    }
    snprintf(line, sizeof(line), "%.*s", usable / 6, author);
    tftLine(line, h * 34 / 100, 1, kSoft);

    const int barWidth = usable * 8 / 10, x = (w - barWidth) / 2, y = h * 44 / 100;
    tft.drawRect(x, y, barWidth, 5 * size, kSoft);
    tft.fillRect(x, y, static_cast<long>(barWidth) * book.page / book.pages, 5 * size, kAccent);
    snprintf(line, sizeof(line), "%u / %u pages", book.page, book.pages);
    tftLine(line, h * 54 / 100, size, kText);
  }

  const uint32_t day = today();
  if (day) {
    snprintf(line, sizeof(line), "Today %lu/%u min", static_cast<unsigned long>(app.todaySec(day) / 60), app.data.goalMin);
    tftLine(line, h * 69 / 100, size, kAccent);
    snprintf(line, sizeof(line), "Streak %u", app.streak(day));
    tftLine(line, h * 80 / 100, size, kText);
  } else {
    tftLine("Open phone page", h * 69 / 100, size, kSoft);
    tftLine("to set date", h * 80 / 100, size, kSoft);
  }
}

void oledLine(const char *text, int y) {
  const int width = oled.getUTF8Width(text);
  oled.drawUTF8(width < 128 ? (128 - width) / 2 : 0, y, text);
}

// The small screen shows the timer and the network.
void drawOled() {
  const uint32_t elapsed = app.elapsed(nowMs());
  const uint32_t target = app.data.timerMin * 60UL;
  uint32_t shown = elapsed;
  if (app.state == rm::State::Idle) shown = target;
  else if (target && elapsed < target) shown = target - elapsed;

  const char *status = "READY";
  if (app.state == rm::State::Idle && !target) status = "READY - NO LIMIT";
  if (app.state == rm::State::Running) status = "READING";
  if (app.state == rm::State::Paused) status = app.timedUp ? "TIME IS UP" : "PAUSED";

  char clock[16];
  const unsigned long hours = shown / 3600, minutes = shown / 60 % 60, seconds = shown % 60;
  if (hours) snprintf(clock, sizeof(clock), "%lu:%02lu:%02lu", hours, minutes, seconds);
  else snprintf(clock, sizeof(clock), "%02lu:%02lu", minutes, seconds);

  String footer;
  if (message[0] && millis() - messageMs < 3000) footer = message;
  else if (millis() / 3000 % 2) footer = address;
  else footer = String("Wi-Fi: ") + networkName;

  static String drawn;
  const String key = String(status) + clock + footer;
  if (key == drawn) return;
  drawn = key;

  oled.clearBuffer();
  oled.setFont(u8g2_font_helvB08_tf);
  oledLine(status, 10);
  oled.setFont(u8g2_font_logisoso22_tn);
  oledLine(clock, 42);
  oled.setFont(u8g2_font_6x12_tf);
  oledLine(footer.c_str(), 62);
  oled.sendBuffer();
}

// ---- phone page ----
long number(const char *name) {  // -1 if missing or not a whole number
  const String text = server.arg(name);
  if (text.length() == 0 || text.length() > 9) return -1;
  for (unsigned i = 0; i < text.length(); ++i) {
    if (text[i] < '0' || text[i] > '9') return -1;
  }
  return text.toInt();
}

void reply(const char *error) {
  if (!error) {
    server.send(200, "application/json", "{}");
    return;
  }
  String body = "{\"error\":";
  rm::jsonText(body, error);
  body += '}';
  server.send(400, "application/json", body);
}

void sendState() {
  const uint32_t day = today();
  String j;
  j.reserve(2500);
  j += "{\"state\":\"";
  j += app.state == rm::State::Idle ? "idle" : app.state == rm::State::Running ? "running" : "paused";
  j += "\",\"timeUp\":";
  j += app.timedUp ? "true" : "false";
  j += ",\"dated\":";
  j += day ? "true" : "false";
  j += ",\"elapsed\":";
  j += app.elapsed(nowMs());
  j += ",\"timer\":";
  j += app.data.timerMin;
  j += ",\"goal\":";
  j += app.data.goalMin;
  j += ",\"today\":";
  j += app.todaySec(day);
  j += ",\"streak\":";
  j += app.streak(day);
  j += ",\"total\":";
  j += app.data.totalSec;
  j += ",\"current\":";
  j += app.data.current;
  j += ",\"books\":[";
  for (int i = 0; i < app.data.count; ++i) {
    const rm::Book &book = app.data.books[i];
    if (i) j += ',';
    j += "{\"title\":";
    rm::jsonText(j, book.title);
    j += ",\"author\":";
    rm::jsonText(j, book.author);
    j += ",\"pages\":";
    j += book.pages;
    j += ",\"page\":";
    j += book.page;
    j += '}';
  }
  j += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void handleAction() {
  // Other websites cannot add this header, so they cannot change your books.
  if (!server.hasHeader("X-ReadMate")) {
    server.send(403, "application/json", "{\"error\":\"Not allowed.\"}");
    return;
  }
  const String action = server.arg("action");
  const char *error = nullptr;
  if (action == "time") {  // the phone's local time, in seconds
    const long long local = atoll(server.arg("t").c_str());
    if (local < 1767225600LL || local > 4102444800LL) {
      error = "The phone's date looks wrong.";
    } else {
      const uint32_t before = today();
      clockOffsetSec = local - static_cast<long long>(nowMs() / 1000);
      if (app.dateArrived(today())) say("Daily goal reached!");
      if (today() != before) save();
    }
  } else if (action == "toggle") {
    doToggle();
  } else if (action == "finish") {
    doFinish();
  } else if (action == "cancel") {
    doDiscard();
  } else {
    if (action == "add") {
      String title = server.arg("title"), author = server.arg("author");
      title.trim();
      author.trim();
      error = app.addBook(title.c_str(), author.c_str(), number("pages"),
                          server.arg("page").length() ? number("page") : 0);
    } else if (action == "delete") {
      error = app.removeBook(number("book"));
    } else if (action == "select") {
      error = app.selectBook(number("book"));
    } else if (action == "page") {
      error = app.setPage(number("book"), number("page"));
    } else if (action == "settings") {
      error = app.setSettings(number("goal"), number("timer"));
      if (!error && today()) app.dateArrived(today());  // a lower goal may now be met
    } else {
      error = "Unknown action.";
    }
    if (!error) save();
  }
  reply(error);
}

// ---- start ----
void startWifi(bool hotspotOnly) {
  bool joined = false;
  if (!hotspotOnly && strlen(HOME_WIFI_NAME) > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(HOME_WIFI_NAME, HOME_WIFI_PASSWORD);
    const uint32_t started = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - started < 15000) delay(250);
    joined = WiFi.status() == WL_CONNECTED;
  }
  if (joined) {
    networkName = HOME_WIFI_NAME;
    address = WiFi.localIP().toString();
  } else {
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP("ReadMate", HOTSPOT_PASSWORD)) Serial.println("The hotspot could not start.");
    networkName = "ReadMate";
    address = WiFi.softAPIP().toString();
  }
  MDNS.begin("readmate");  // http://readmate.local
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, BUZZER_IDLE);
  pinMode(PIN_BUTTON_A, INPUT_PULLUP);
  pinMode(PIN_BUTTON_B, INPUT_PULLUP);
  delay(100);
  const bool hotspotOnly = digitalRead(PIN_BUTTON_B) == LOW;  // hold B at power-on

#if TFT_TYPE == TFT_ST7789
  // Mode 3 is needed by 1.3 inch modules that have no CS pin.
  tft.init(TFT_WIDTH_PX, TFT_HEIGHT_PX, SPI_MODE3);
#elif TFT_TYPE == TFT_ST7735
  tft.initR(ST7735_TAB);
#else
  tft.begin();
#endif
  tft.setRotation(TFT_ROTATE);
#if TFT_INVERT >= 0
  tft.invertDisplay(TFT_INVERT);
#endif
  tft.fillScreen(kBack);
  tftLine("ReadMate", tft.height() / 2 - 8, 2, kAccent);

  oled.setI2CAddress(OLED_ADDRESS << 1);
  oled.begin();
  oled.setFont(u8g2_font_6x12_tf);
  oled.clearBuffer();
  oledLine("Starting Wi-Fi...", 36);
  oled.sendBuffer();

  load();
  startWifi(hotspotOnly);

  static const char *headers[] = {"X-ReadMate"};
  server.collectHeaders(headers, 1);
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", PHONE_PAGE); });
  server.on("/state", HTTP_GET, sendState);
  server.on("/do", HTTP_POST, handleAction);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  // A button already held now must not count as a press.
  buttonA.down = digitalRead(PIN_BUTTON_A) == LOW;
  buttonB.down = digitalRead(PIN_BUTTON_B) == LOW;
  buttonA.fired = buttonB.fired = true;

  Serial.printf("Ready. Join Wi-Fi \"%s\", then open http://%s\n", networkName.c_str(), address.c_str());
  beep(1);
}

void loop() {
  server.handleClient();
  handleButtons();
  if (app.checkTimeUp(nowMs())) {
    say("Time is up!");
    beep(5);
  }
  updateBuzzer();
  if (tftStale || today() != shownDay) {
    tftStale = false;
    shownDay = today();
    drawTft();
  }
  if (millis() - oledMs >= 200) {
    oledMs = millis();
    drawOled();
  }
  delay(2);
}
